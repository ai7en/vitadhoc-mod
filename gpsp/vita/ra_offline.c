/* SPDX-License-Identifier: MIT OR GPL-2.0-or-later
 * Copyright (c) 2026 Retro Adhoc contributors */
/* ra_offline.c -- see ra_offline.h. */
#include "ra_offline.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>

#include "rc_api_runtime.h"

#define DAY_S        (24L * 3600L)
#define RETRY_TICKS  (60u * 30u * 10u)   /* about five minutes of pumps */
#define SET_FILE     "retroachievements-offline.txt"
#define QUEUE_FILE   "ra_queue.txt"
#define CACHE_DIR    "ra_cache"

typedef struct qent
{
   unsigned game, ach, hard;
   long when;
   char hash[36], user[48];
} qent;

static struct
{
   int   inited, on;
   long  last_sync;
   char  set_path[600], queue_path[600], cache_dir[600], host[96];
   int   queued;
   int   sync_on, sync_left;
   unsigned wait;
   qent *sq;
   char *sq_ok;
   int   sq_n;
   void (*log)(const char *);
   void (*notice)(int);
} O;

static void say_s(const char *fmt, const char *a)
{
   char line[200];
   if (O.log)
   {
      snprintf(line, sizeof(line), fmt, a);
      O.log(line);
   }
}

static void say_l(const char *fmt, long a)
{
   char line[200];
   if (O.log)
   {
      snprintf(line, sizeof(line), fmt, a);
      O.log(line);
   }
}

static void save_settings(void)
{
   FILE *f = fopen(O.set_path, "w");
   if (!f)
      return;
   fprintf(f, "# RetroAchievements offline mode.\noffline=%d\nlast_sync=%ld\n",
           O.on, O.last_sync);
   fclose(f);
}

static void load_settings(void)
{
   FILE *f = fopen(O.set_path, "r");
   char line[96];
   O.on = 1;
   O.last_sync = 0;
   if (!f)
      return;
   while (fgets(line, sizeof(line), f))
   {
      if (!strncmp(line, "offline=", 8))
         O.on = atoi(line + 8) != 0;
      else if (!strncmp(line, "last_sync=", 10))
         O.last_sync = atol(line + 10);
   }
   fclose(f);
}

static qent *queue_read(int *n)
{
   FILE *f = fopen(O.queue_path, "r");
   qent *q = NULL, e;
   int cnt = 0, cap = 0;
   *n = 0;
   if (!f)
      return NULL;
   while (fscanf(f, "%u %u %u %ld %35s %47s", &e.game, &e.ach, &e.hard,
                 &e.when, e.hash, e.user) == 6)
   {
      if (cnt == cap)
      {
         qent *g = (qent *)realloc(q, (size_t)(cap = cap ? cap * 2 : 16) *
                                         sizeof(*q));
         if (!g)
            break;
         q = g;
      }
      q[cnt++] = e;
   }
   fclose(f);
   *n = cnt;
   return q;
}

static void queue_write(const qent *q, int n)
{
   int i;
   FILE *f;
   if (n <= 0)
   {
      remove(O.queue_path);
      O.queued = 0;
      return;
   }
   f = fopen(O.queue_path, "w");
   if (!f)
      return;
   for (i = 0; i < n; i++)
      fprintf(f, "%u %u %u %ld %s %s\n", q[i].game, q[i].ach, q[i].hard,
              q[i].when, q[i].hash, q[i].user);
   fclose(f);
   O.queued = n;
}

static void queue_add(const qent *e)
{
   FILE *f = fopen(O.queue_path, "a");
   if (!f)
      return;
   fprintf(f, "%u %u %u %ld %s %s\n", e->game, e->ach, e->hard, e->when,
           e->hash, e->user);
   fclose(f);
   O.queued++;
}

void raoff_init(const char *data, const char *host)
{
   int n;
   qent *q;
   {
      void (*lg)(const char *) = O.log;
      void (*nt)(int) = O.notice;
      memset(&O, 0, sizeof(O));
      O.log = lg;
      O.notice = nt;
   }
   snprintf(O.set_path, sizeof(O.set_path), "%s/%s", data, SET_FILE);
   snprintf(O.queue_path, sizeof(O.queue_path), "%s/%s", data, QUEUE_FILE);
   snprintf(O.cache_dir, sizeof(O.cache_dir), "%s/%s", data, CACHE_DIR);
   snprintf(O.host, sizeof(O.host), "%s", host ? host : "");
   load_settings();
   q = queue_read(&n);
   free(q);
   O.queued = n;
   O.inited = 1;
   if (O.on && !O.last_sync)
   {
      O.last_sync = (long)time(NULL);   /* the first day starts now */
      save_settings();
   }
   say_l("ra_offline on=%ld", O.on);
}

int raoff_enabled(void) { return O.inited && O.on; }
int raoff_waiting(void) { return O.queued; }

void raoff_set_enabled(int on)
{
   if (!O.inited)
      return;
   O.on = on ? 1 : 0;
   save_settings();
   say_l("ra_offline_setting on=%ld", O.on);
}

void raoff_set_log(void (*fn)(const char *)) { O.log = fn; }
void raoff_set_notice(void (*fn)(int)) { O.notice = fn; }

/* ---- the kept answers ------------------------------------------------------- */

static int param(const char *post, const char *name, char *out, size_t cap)
{
   size_t n = strlen(name), i = 0;
   const char *p = post;
   out[0] = '\0';
   while (p && *p)
   {
      if (!strncmp(p, name, n) && p[n] == '=')
      {
         for (p += n + 1; *p && *p != '&' && i + 1 < cap; p++)
            out[i++] = ((*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'z') ||
                        (*p >= 'A' && *p <= 'Z') || *p == '-') ? *p : '_';
         out[i] = '\0';
         return 1;
      }
      p = strchr(p, '&');
      if (p)
         p++;
   }
   return 0;
}

static char *cache_read(const char *key, size_t *len, long *when)
{
   char path[700], line[48];
   FILE *f;
   long n;
   char *b;
   snprintf(path, sizeof(path), "%s/%s.txt", O.cache_dir, key);
   f = fopen(path, "rb");
   if (!f)
      return NULL;
   if (!fgets(line, sizeof(line), f) || strncmp(line, "T ", 2))
   {
      fclose(f);
      return NULL;
   }
   *when = atol(line + 2);
   n = ftell(f);
   fseek(f, 0, SEEK_END);
   *len = (size_t)(ftell(f) - n);
   fseek(f, n, SEEK_SET);
   b = (char *)malloc(*len + 1);
   if (b && fread(b, 1, *len, f) != *len)
   {
      free(b);
      b = NULL;
   }
   fclose(f);
   if (b)
      b[*len] = '\0';
   return b;
}

static void cache_write(const char *key, const char *body, size_t len)
{
   char path[700], tmp[710];
   FILE *f;
   mkdir(O.cache_dir, 0777);
   snprintf(path, sizeof(path), "%s/%s.txt", O.cache_dir, key);
   snprintf(tmp, sizeof(tmp), "%s.tmp", path);
   f = fopen(tmp, "wb");
   if (!f)
      return;
   fprintf(f, "T %ld\n", (long)time(NULL));
   if (fwrite(body, 1, len, f) != len || fclose(f) != 0)
   {
      remove(tmp);
      return;
   }
   remove(path);
   if (rename(tmp, path) != 0)
      remove(tmp);
}

/* The queued unlocks of a game, put into a start-session answer. */
static char *insert_after(char *s, const char *marker, const char *ins)
{
   char *p = strstr(s, marker), *o;
   size_t a, il = strlen(ins), sl = strlen(s);
   int empty;
   if (!p || !il)
      return s;
   p += strlen(marker);
   a = (size_t)(p - s);
   empty = *p == ']';
   o = (char *)malloc(sl + il + 2);
   if (!o)
      return s;
   memcpy(o, s, a);
   memcpy(o + a, ins, il);
   if (!empty)
      o[a + il] = ',';
   memcpy(o + a + il + (empty ? 0 : 1), s + a, sl - a + 1);
   free(s);
   return o;
}

static char *overlay(char *body, unsigned game)
{
   int n, i;
   qent *q;
   char soft[512], hard[512];
   size_t ls = 0, lh = 0;
   if (!body)
      return NULL;
   q = queue_read(&n);
   soft[0] = hard[0] = '\0';
   for (i = 0; i < n; i++)
   {
      char e[64];
      int l;
      if (q[i].game != game)
         continue;
      l = snprintf(e, sizeof(e), "{\"ID\":%u,\"When\":%ld}", q[i].ach,
                   q[i].when);
      if (q[i].hard && lh + (size_t)l + 2 < sizeof(hard))
         lh += (size_t)snprintf(hard + lh, sizeof(hard) - lh, "%s%s",
                                lh ? "," : "", e);
      else if (!q[i].hard && ls + (size_t)l + 2 < sizeof(soft))
         ls += (size_t)snprintf(soft + ls, sizeof(soft) - ls, "%s%s",
                                ls ? "," : "", e);
   }
   free(q);
   body = insert_after(body, "\"Unlocks\":[", soft);
   return insert_after(body, "\"HardcoreUnlocks\":[", hard);
}

static char *dup(const char *s)
{
   size_t n = strlen(s) + 1;
   char *d = (char *)malloc(n);
   if (d)
      memcpy(d, s, n);
   return d;
}

static void api_of(const char *post, char *out, size_t cap)
{
   const char *r = post ? strstr(post, "r=") : NULL;
   size_t n = 0;
   if (r && (r == post || r[-1] == '&'))
      for (r += 2; r[n] && r[n] != '&' && n + 1 < cap; n++)
         out[n] = r[n];
   out[n] = '\0';
}

int raoff_plan_call(const char *post, raoff_plan *p, const raoff_ctx *c)
{
   char api[24], a[48], b[48];
   memset(p, 0, sizeof(*p));
   if (!O.inited || !O.on || !post)
      return 0;
   api_of(post, api, sizeof(api));
   if (!strcmp(api, "ping") || !strcmp(api, "submitlboard"))
   {
      p->fake = dup(!strcmp(api, "ping")
         ? "{\"Success\":true}"
         : "{\"Success\":true,\"Response\":{\"Score\":0,\"BestScore\":0,"
           "\"RankInfo\":{\"Rank\":0,\"NumEntries\":0},\"TopEntries\":[]}}");
      p->fake_status = 200;
      return p->fake != NULL;
   }
   if (!strcmp(api, "awardachievement"))
   {
      char body[160];
      qent e;
      memset(&e, 0, sizeof(e));
      param(post, "a", a, sizeof(a));
      param(post, "h", b, sizeof(b));
      e.ach = (unsigned)atoi(a);
      e.hard = (unsigned)atoi(b);
      e.game = c->game_id;
      e.when = (long)time(NULL);
      snprintf(e.hash, sizeof(e.hash), "%s",
               c->hash && c->hash[0] ? c->hash : "-");
      snprintf(e.user, sizeof(e.user), "%s",
               c->user && c->user[0] ? c->user : "-");
      queue_add(&e);
      say_l("ra_queued waiting=%ld", O.queued);
      snprintf(body, sizeof(body),
               "{\"Success\":true,\"Score\":0,\"SoftcoreScore\":0,"
               "\"AchievementID\":%u}", e.ach);
      p->fake = dup(body);
      p->fake_status = 200;
      return p->fake != NULL;
   }
   if (!strcmp(api, "login2"))
   {
      param(post, "u", a, sizeof(a));
      snprintf(p->key, sizeof(p->key), "login-%s", a);
      if (param(post, "p", b, sizeof(b)))
         return 0;                 /* a password sign-in asks the server */
   }
   else if (!strcmp(api, "gameid"))
   {
      param(post, "m", a, sizeof(a));
      snprintf(p->key, sizeof(p->key), "gameid-%s", a);
   }
   else if (!strcmp(api, "achievementsets"))
   {
      if (!param(post, "m", a, sizeof(a)))
         param(post, "g", a, sizeof(a));
      snprintf(p->key, sizeof(p->key), "sets-%s", a);
   }
   else if (!strcmp(api, "patch"))
   {
      if (!param(post, "g", a, sizeof(a)))
         param(post, "m", a, sizeof(a));
      snprintf(p->key, sizeof(p->key), "patch-%s", a);
   }
   else if (!strcmp(api, "startsession"))
   {
      param(post, "g", a, sizeof(a));
      param(post, "h", b, sizeof(b));
      snprintf(p->key, sizeof(p->key), "session-%s-%s", a, b);
      p->game = (unsigned)atoi(a);
   }
   else
      return 0;
   {
      size_t len = 0;
      long when = 0, now = (long)time(NULL);
      char *body = cache_read(p->key, &len, &when);
      int fresh = body && now >= when && now - when < DAY_S;
      if (body && (fresh || !c->online))
      {
         p->fake = p->game ? overlay(body, p->game) : body;
         p->fake_status = 200;
         say_s("ra_cache hit key=%s", p->key);
         return p->fake != NULL;
      }
      free(body);
      if (!c->online)
      {
         if (p->game)
         {
            p->fake = overlay(dup("{\"Success\":true,\"Unlocks\":[],"
                                  "\"HardcoreUnlocks\":[]}"), p->game);
            p->fake_status = 200;
         }
         else
         {
            p->fake = dup("");
            p->fake_status = RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR;
         }
         say_s("ra_cache miss key=%s", p->key);
         return p->fake != NULL;
      }
   }
   return 0;
}

void raoff_plan_free(raoff_plan *p)
{
   free(p->fake);
   p->fake = NULL;
}

char *raoff_answer(const raoff_plan *p, int *status, const char *body,
                   size_t *len)
{
   char *kept = NULL;
   if (p->key[0] && !p->fake)
   {
      int ok = *status == 200 && body && strstr(body, "\"Success\":true");
      if (ok)
         cache_write(p->key, body, *len);
      else if (*status != 200)
      {
         size_t kl = 0;
         long when = 0;
         kept = cache_read(p->key, &kl, &when);
         if (kept)
         {
            say_s("ra_cache fallback key=%s", p->key);
            *status = 200;
            *len = kl;
            body = kept;
         }
      }
   }
   if (p->game && *status == 200 && body)
   {
      char *o = overlay(dup(body), p->game);
      free(kept);
      if (o)
      {
         *len = strlen(o);
         return o;
      }
      return NULL;
   }
   return kept;
}

/* ---- sending the queue ------------------------------------------------------ */

static void RC_CCONV sync_cb(const rc_api_server_response_t *r, void *ud)
{
   int i = (int)(uintptr_t)ud - 1;
   int ok = r->http_status_code == 200 && r->body &&
            (strstr(r->body, "\"Success\":true") ||
             strstr(r->body, "User already has"));
   int sent = 0, keep = 0, k, n;
   qent *now;
   if (O.sq_ok && i >= 0 && i < O.sq_n && ok)
      O.sq_ok[i] = 1;
   if (--O.sync_left > 0)
      return;
   for (k = 0; O.sq && k < O.sq_n; k++)
   {
      if (O.sq_ok[k])
         sent++;
      else
         O.sq[keep++] = O.sq[k];
   }
   /* what was queued meanwhile stays */
   now = queue_read(&n);
   if (O.sq && now && n > O.sq_n)
   {
      qent *all = (qent *)malloc((size_t)(keep + n - O.sq_n) * sizeof(*all));
      if (all)
      {
         memcpy(all, O.sq, (size_t)keep * sizeof(*all));
         memcpy(all + keep, now + O.sq_n, (size_t)(n - O.sq_n) * sizeof(*all));
         queue_write(all, keep + n - O.sq_n);
         free(all);
         keep = -1;
      }
   }
   free(now);
   if (O.sq && keep >= 0)
      queue_write(O.sq, keep);
   free(O.sq);
   free(O.sq_ok);
   O.sq = NULL;
   O.sq_ok = NULL;
   O.sq_n = 0;
   O.sync_on = 0;
   say_l("ra_sync sent=%ld", sent);
   if (sent)
   {
      O.last_sync = (long)time(NULL);
      save_settings();
      if (O.notice)
         O.notice(sent);
   }
   else
      O.wait = RETRY_TICKS;
}

static void drop_sync(void)
{
   free(O.sq);
   free(O.sq_ok);
   O.sq = NULL;
   O.sq_ok = NULL;
   O.sq_n = 0;
   O.sync_on = 0;
}

void raoff_sync_tick(rc_client_t *rc, int online, int busy, raoff_send_fn send,
                     void *host)
{
   const rc_client_user_t *u;
   long now;
   int i;
   if (!O.inited || !O.queued || O.sync_on || !rc)
      return;
   now = (long)time(NULL);
   /* On: once a day.  Off: as soon as the network is there. */
   if (O.on && O.last_sync && now >= O.last_sync && now - O.last_sync < DAY_S)
      return;
   if (O.wait && --O.wait)
      return;
   u = rc_client_get_user_info(rc);
   if (!u || !online || busy)
      return;
   O.sq = queue_read(&O.sq_n);
   O.sq_ok = O.sq_n ? (char *)calloc((size_t)O.sq_n, 1) : NULL;
   if (!O.sq || !O.sq_ok)
   {
      drop_sync();
      O.wait = RETRY_TICKS;
      return;
   }
   O.sync_on = 1;
   O.sync_left = 0;
   for (i = 0; i < O.sq_n; i++)
   {
      rc_api_award_achievement_request_t p;
      rc_api_host_t h;
      rc_api_request_t req;
      if (strcmp(O.sq[i].user, u->username))
         continue;                 /* another account's: stays */
      memset(&p, 0, sizeof(p));
      p.username = u->username;
      p.api_token = u->token;
      p.achievement_id = O.sq[i].ach;
      p.hardcore = O.sq[i].hard;
      p.game_hash = strcmp(O.sq[i].hash, "-") ? O.sq[i].hash : NULL;
      p.seconds_since_unlock = now > O.sq[i].when
                               ? (uint32_t)(now - O.sq[i].when) : 0;
      h.host = O.host[0] ? O.host : NULL;
      h.media_host = NULL;
      if (rc_api_init_award_achievement_request_hosted(&req, &p, &h) != RC_OK)
         continue;
      if (send(host, req.url, req.post_data, req.content_type, sync_cb,
               (void *)(uintptr_t)(i + 1)) == 0)
         O.sync_left++;
      rc_api_destroy_request(&req);
   }
   if (!O.sync_left)
   {
      drop_sync();
      O.wait = RETRY_TICKS;
   }
}

void raoff_shutdown(void)
{
   drop_sync();
}
