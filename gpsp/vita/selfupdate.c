/* SPDX-License-Identifier: MIT OR GPL-2.0-or-later
 * Copyright (c) 2026 VitAdhoc contributors */
/* selfupdate.c -- see selfupdate.h. */
#include "selfupdate.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fe_evt.h"
#include "selfup_fetch.h"
#include "selfup_pure.h"

#if defined(__vita__)
#include <dirent.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/stat.h>
#include <psp2/appmgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/promoterutil.h>
#include <psp2/sysmodule.h>

#define APP_ID "RADH00001"
#define SU_MAX_PACKAGE (48u * 1024u * 1024u)

static struct
{
   int state;
   volatile int worker_done;            /* the thread's, read by the UI thread */
   volatile int worker_ok;
   int announced;
   SceUID thid;
   char root[400], dir[440], vpk[460], pkg[460], helper[460];
   char version[24];
   char sha[65];
   unsigned long long size;
   char why[96];
   su_fetch fetch;
} S;

const char *su_why(void) { return S.why; }
int su_state(void) { return S.state; }

static void fail(const char *why)
{
   snprintf(S.why, sizeof(S.why), "%s", why);
   fe_evt("selfupdate failed why=\"%s\"", S.why);
}

/* ---- files ------------------------------------------------------------------ */

static void rm_tree(const char *path)
{
   DIR *d = opendir(path);
   struct dirent *e;
   if (!d)
   {
      remove(path);
      return;
   }
   while ((e = readdir(d)) != NULL)
   {
      char p[600];
      if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
         continue;
      snprintf(p, sizeof(p), "%s/%s", path, e->d_name);
      rm_tree(p);
   }
   closedir(d);
   rmdir(path);
}

static int copy_file(const char *from, const char *to)
{
   static char buf[32768];
   FILE *a = fopen(from, "rb"), *b;
   size_t n;
   int ok = 1;
   if (!a)
      return -1;
   b = fopen(to, "wb");
   if (!b)
   {
      fclose(a);
      return -1;
   }
   while ((n = fread(buf, 1, sizeof(buf), a)) > 0)
      if (fwrite(buf, 1, n, b) != n)
      {
         ok = 0;
         break;
      }
   fclose(a);
   if (fclose(b) != 0)
      ok = 0;
   return ok ? 0 : -1;
}

static int copy_tree(const char *from, const char *to)
{
   DIR *d = opendir(from);
   struct dirent *e;
   int rc = 0;
   if (!d)
      return -1;
   mkdir(to, 0777);
   while ((e = readdir(d)) != NULL && rc == 0)
   {
      char a[600], b[600];
      struct stat st;
      if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
         continue;
      snprintf(a, sizeof(a), "%s/%s", from, e->d_name);
      snprintf(b, sizeof(b), "%s/%s", to, e->d_name);
      if (stat(a, &st) == 0 && S_ISDIR(st.st_mode))
         rc = copy_tree(a, b);
      else
         rc = copy_file(a, b);
   }
   closedir(d);
   return rc;
}

/* ---- the system's package installer ------------------------------------------- */

static int load_paf(void)
{
   static uint32_t argp[] = { 0x180000, (uint32_t)-1, (uint32_t)-1, 1, (uint32_t)-1, (uint32_t)-1 };
   int result = -1;
   SceSysmoduleOpt opt = { .flags = sizeof(opt), .result = &result, .unused = { -1, -1 } };
   return sceSysmoduleLoadModuleInternalWithArg(SCE_SYSMODULE_INTERNAL_PAF, sizeof(argp), argp, &opt);
}

static void unload_paf(void)
{
   SceSysmoduleOpt opt = { 0 };
   sceSysmoduleUnloadModuleInternalWithArg(SCE_SYSMODULE_INTERNAL_PAF, 0, NULL, &opt);
}

/* mode 0: install the package folder `arg`; 1: delete the app id `arg` */
static int promoter(int mode, const char *arg)
{
   int res = load_paf();
   if (res < 0)
      return res;
   res = sceSysmoduleLoadModuleInternal(SCE_SYSMODULE_INTERNAL_PROMOTER_UTIL);
   if (res < 0)
   {
      unload_paf();
      return res;
   }
   res = scePromoterUtilityInit();
   if (res >= 0)
   {
      res = mode == 0 ? scePromoterUtilityPromotePkgWithRif(arg, 1)
                      : scePromoterUtilityDeletePkg(arg);
      scePromoterUtilityExit();
   }
   sceSysmoduleUnloadModuleInternal(SCE_SYSMODULE_INTERNAL_PROMOTER_UTIL);
   unload_paf();
   return res;
}

/* ---- start-up: the Updater's report ---------------------------------------------- */

static struct { int have, ok; char text[96]; } R;

static int cleanup_thread(SceSize args, void *argp)
{
   (void)args;
   (void)argp;
   {
      char dir[440];
      snprintf(dir, sizeof(dir), "%s/update", S.root);
      rm_tree(dir);
   }
   {
      struct stat st;
      if (stat("ux0:app/" SU_HELPER_ID, &st) == 0)
      {
         int rc = promoter(1, SU_HELPER_ID);
         fe_evt("selfupdate helper_removed rc=0x%08x", (unsigned)rc);
      }
   }
   return sceKernelExitDeleteThread(0);
}

void su_init(const char *root)
{
   char path[460];
   FILE *f;
   struct stat st;
   int leftover;
   memset(&S, 0, sizeof(S));
   snprintf(S.root, sizeof(S.root), "%s", root);
   snprintf(S.dir, sizeof(S.dir), "%s/update", root);
   snprintf(S.vpk, sizeof(S.vpk), "%s/RetroAdhoc.vpk", S.dir);
   snprintf(S.pkg, sizeof(S.pkg), "%s/pkg", S.dir);
   snprintf(S.helper, sizeof(S.helper), "%s/helper", S.dir);
   memset(&R, 0, sizeof(R));
   snprintf(path, sizeof(path), "%s/result.txt", S.dir);
   f = fopen(path, "r");
   if (f)
   {
      char line[96];
      if (fgets(line, sizeof(line), f))
      {
         char *nl = strchr(line, '\n');
         if (nl)
            *nl = '\0';
         nl = strchr(line, '\r');
         if (nl)
            *nl = '\0';
         R.have = line[0] != '\0';
         R.ok = !strncmp(line, "ok", 2);
         snprintf(R.text, sizeof(R.text), "%s", line);
      }
      fclose(f);
   }
   leftover = R.have || stat(S.dir, &st) == 0 || stat("ux0:app/" SU_HELPER_ID, &st) == 0;
   if (R.have)
      fe_evt("selfupdate result ok=%d text=\"%s\"", R.ok, R.text);
   if (leftover)
   {
      SceUID t = sceKernelCreateThread("radh_update_clean", cleanup_thread,
                                       0x10000100, 0x10000, 0, 0, NULL);
      if (t >= 0)
         sceKernelStartThread(t, 0, NULL);
   }
}

int su_take_result(int *ok, char *text, size_t cap)
{
   if (!R.have)
      return 0;
   R.have = 0;
   if (ok)
      *ok = R.ok;
   if (text && cap)
      snprintf(text, cap, "%s", R.text);
   return 1;
}

/* ---- the worker: SHA-256, unpack, install the Updater ------------------------------ */

static int worker(SceSize args, void *argp)
{
   char hex[65], p[480];
   struct stat st;
   FILE *f;
   int n, rc;
   (void)args;
   (void)argp;

   if (stat(S.vpk, &st) != 0 || (unsigned long long)st.st_size != S.size)
   {
      fail("size");
      goto end;
   }
   if (su_sha256_file(S.vpk, hex) != 0 || strcmp(hex, S.sha) != 0)
   {
      fail("sha256");
      goto end;
   }
   rm_tree(S.pkg);
   n = su_unpack(S.vpk, S.pkg);
   if (n < 3)
   {
      char w[40];
      snprintf(w, sizeof(w), "unpack %d", n);
      fail(w);
      goto end;
   }
   /* the package is ours: its param.sfo names this app */
   snprintf(p, sizeof(p), "%s/sce_sys/param.sfo", S.pkg);
   f = fopen(p, "rb");
   if (!f)
   {
      fail("param.sfo");
      goto end;
   }
   {
      static unsigned char sfo[8192];
      size_t got = fread(sfo, 1, sizeof(sfo), f), i;
      int found = 0;
      fclose(f);
      for (i = 0; got >= 9 && i + 9 <= got; i++)
         if (!memcmp(sfo + i, APP_ID, 9))
         {
            found = 1;
            break;
         }
      if (!found)
      {
         fail("title id");
         goto end;
      }
   }
   snprintf(p, sizeof(p), "%s/eboot.bin", S.pkg);
   if (stat(p, &st) != 0)
   {
      fail("eboot");
      goto end;
   }
   remove(S.vpk);                       /* the card has room for one copy */
   snprintf(p, sizeof(p), "%s/version.txt", S.dir);
   f = fopen(p, "w");
   if (f)
   {
      fprintf(f, "%s\n", S.version);
      fclose(f);
   }
   rm_tree(S.helper);
   if (copy_tree("app0:updater", S.helper) != 0)
   {
      fail("helper copy");
      goto end;
   }
   rc = promoter(0, S.helper);
   fe_evt("selfupdate helper_install rc=0x%08x", (unsigned)rc);
   if (rc < 0)
   {
      char w[40];
      snprintf(w, sizeof(w), "installer 0x%08x", (unsigned)rc);
      fail(w);
      goto end;
   }
   rm_tree(S.helper);
   S.worker_ok = 1;
end:
   S.worker_done = 1;
   return sceKernelExitDeleteThread(0);
}

/* ---- the frame's side ------------------------------------------------------------------ */

int su_begin(const upd_asset *a, const char *version)
{
   if (!a || S.state == SU_DOWNLOAD || S.state == SU_PREPARE || S.state == SU_READY)
      return -1;
   if (a->size == 0 || a->size > SU_MAX_PACKAGE || !a->sha256[0])
      return -1;
   mkdir(S.dir, 0777);
   remove(S.vpk);
   S.size = a->size;
   snprintf(S.sha, sizeof(S.sha), "%s", a->sha256);
   snprintf(S.version, sizeof(S.version), "%s", version ? version : "");
   S.why[0] = '\0';
   S.worker_done = S.worker_ok = 0;
   if (su_fetch_start(&S.fetch, a->url, S.vpk, SU_MAX_PACKAGE) != 0)
   {
      fail(S.fetch.why);
      return -1;
   }
   S.state = SU_DOWNLOAD;
   fe_evt("selfupdate download version=%s bytes=%llu", S.version, S.size);
   return 0;
}

int su_poll(void)
{
   if (S.state == SU_DOWNLOAD)
   {
      int rc = su_fetch_poll(&S.fetch);
      if (rc == 0)
         return 0;
      fe_evt("selfupdate downloaded ok=%d bytes=%lu hops=%d", rc > 0,
             S.fetch.got, S.fetch.hops);
      if (rc < 0)
      {
         fail(S.fetch.why);
         S.state = SU_FAILED;
         return 1;
      }
      S.thid = sceKernelCreateThread("radh_update", worker, 0x10000100, 0x20000, 0, 0, NULL);
      if (S.thid < 0 || sceKernelStartThread(S.thid, 0, NULL) < 0)
      {
         fail("thread");
         S.state = SU_FAILED;
         return 1;
      }
      S.state = SU_PREPARE;
      return 0;
   }
   if (S.state == SU_PREPARE && S.worker_done)
   {
      S.state = S.worker_ok ? SU_READY : SU_FAILED;
      fe_evt("selfupdate prepared ok=%d", S.worker_ok);
      return 1;
   }
   return 0;
}

int su_percent(void)
{
   if (S.state != SU_DOWNLOAD || !S.size)
      return 0;
   return (int)((unsigned long long)S.fetch.got * 100 / S.size);
}

void su_cancel_download(void)
{
   if (S.state != SU_DOWNLOAD)
      return;
   su_fetch_cancel(&S.fetch);
   S.state = SU_IDLE;
   fe_evt("selfupdate download cancelled");
}

void su_launch(void)
{
   if (S.state != SU_READY)
      return;
   /* sent twice, 10 ms apart, as VitaShell's updater does; nothing runs
    * between the request and the exit */
   sceAppMgrLaunchAppByUri(0xFFFFF, "psgm:play?titleid=" SU_HELPER_ID);
   sceKernelDelayThread(10000);
   sceAppMgrLaunchAppByUri(0xFFFFF, "psgm:play?titleid=" SU_HELPER_ID);
   sceKernelExitProcess(0);
}

#else /* the twin: no package installer */

void su_init(const char *root) { (void)root; }
int  su_take_result(int *ok, char *text, size_t cap) { (void)ok; (void)text; (void)cap; return 0; }
int  su_begin(const upd_asset *a, const char *version) { (void)a; (void)version; return -1; }
int  su_poll(void) { return 0; }
int  su_state(void) { return SU_IDLE; }
int  su_percent(void) { return 0; }
void su_cancel_download(void) { }
const char *su_why(void) { return ""; }
void su_launch(void) { }

#endif
