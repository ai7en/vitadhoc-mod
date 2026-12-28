/* SPDX-License-Identifier: MIT */
/* shader_user.c -- see shader_user.h. */
#include "shader_user.h"
#include "selfup_pure.h"     /* su_unpack: a ZIP into a folder, CRC checked */

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>

#define PATH_CAP   512
#define DEPTH_MAX  5

static int ends_with(const char *s, const char *ext)
{
   size_t n = strlen(s), m = strlen(ext), i;
   if (n <= m)
      return 0;
   for (i = 0; i < m; i++)
      if (tolower((unsigned char)s[n - m + i]) != ext[i])
         return 0;
   return 1;
}

static int is_dir(const char *path)
{
   struct stat st;
   return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static int join(char *out, size_t cap, const char *a, const char *b)
{
   int n = *a ? snprintf(out, cap, "%s/%s", a, b) : snprintf(out, cap, "%s", b);
   return n > 0 && (size_t)n < cap ? 0 : -1;
}

/* A whole text file of at most `max` bytes, NUL terminated, without a BOM. */
static char *slurp(const char *path, size_t max)
{
   FILE *f = fopen(path, "rb");
   char *s;
   size_t n;
   if (!f)
      return NULL;
   s = (char *)malloc(max + 2);
   if (!s)
   {
      fclose(f);
      return NULL;
   }
   n = fread(s, 1, max + 1, f);
   fclose(f);
   if (n > max || memchr(s, '\0', n))
   {
      free(s);
      return NULL;
   }
   s[n] = '\0';
   if (n >= 3 && !memcmp(s, "\xEF\xBB\xBF", 3))
      memmove(s, s + 3, n - 2);
   return s;
}

/* `rel` seen from the folder of `from` (both below the root), with "." and
 * ".." resolved.  -1 when it would leave the root. */
static int resolve(const char *from, const char *rel, char *out, size_t cap)
{
   char tmp[PATH_CAP], *part, *next;
   const char *slash = strrchr(from, '/');
   size_t n = 0;
   int dn = slash ? (int)(slash - from) : 0;
   if (rel[0] == '/' || strchr(rel, ':') ||
       snprintf(tmp, sizeof(tmp), "%.*s/%s", dn, from, rel) >= (int)sizeof(tmp))
      return -1;
   for (part = tmp; *part; )
      if (*part == '\\')
         *part++ = '/';
      else
         part++;
   out[0] = '\0';
   for (part = tmp; part; part = next)
   {
      next = strchr(part, '/');
      if (next)
         *next++ = '\0';
      if (!*part || !strcmp(part, "."))
         continue;
      if (!strcmp(part, ".."))
      {
         char *cut = strrchr(out, '/');
         if (!n)
            return -1;
         n = cut ? (size_t)(cut - out) : 0;
         out[n] = '\0';
         continue;
      }
      if (n + strlen(part) + 2 > cap)
         return -1;
      n += (size_t)sprintf(out + n, "%s%s", n ? "/" : "", part);
   }
   return n ? 0 : -1;
}

/* ---- presets ------------------------------------------------------------- */

/* The value of `key` in a .cgp text: key = "value" or key = value. */
static int preset_value(const char *text, const char *key, char *out, size_t cap)
{
   size_t kn = strlen(key);
   const char *p = text;
   while (*p)
   {
      const char *e = strchr(p, '\n');
      const char *s = p;
      if (!e)
         e = p + strlen(p);
      while (s < e && isspace((unsigned char)*s))
         s++;
      if ((size_t)(e - s) > kn && !memcmp(s, key, kn))
      {
         s += kn;
         while (s < e && (*s == ' ' || *s == '\t'))
            s++;
         if (s < e && *s == '=')
         {
            const char *z;
            for (s++; s < e && (*s == ' ' || *s == '\t' || *s == '"'); )
               s++;
            for (z = s; z < e && *z != '"' && *z != '#' && *z != '\r'; )
               z++;
            while (z > s && isspace((unsigned char)z[-1]))
               z--;
            if ((size_t)(z - s) >= cap)
               return 0;
            memcpy(out, s, (size_t)(z - s));
            out[z - s] = '\0';
            return 1;
         }
      }
      p = *e ? e + 1 : e;
   }
   return 0;
}

/* A preset of one pass without lookup textures: its .cg (below the root). */
static int preset_read(const char *dir, const char *name, char *cg, size_t cgcap,
                       int *linear)
{
   char path[PATH_CAP], v[USHD_NAME], *text;
   int ok = 0;
   if (join(path, sizeof(path), dir, name) != 0 || !(text = slurp(path, 16384)))
      return 0;
   if (preset_value(text, "shaders", v, sizeof(v)) && atoi(v) == 1 &&
       !preset_value(text, "textures", v, sizeof(v)) &&
       preset_value(text, "shader0", v, sizeof(v)) && ends_with(v, ".cg") &&
       resolve(name, v, cg, cgcap) == 0)
   {
      ok = 1;
      if (linear)
         *linear = preset_value(text, "filter_linear0", v, sizeof(v)) &&
                   (!strcmp(v, "true") || !strcmp(v, "1"));
   }
   free(text);
   return ok;
}

/* ---- #include ------------------------------------------------------------ */

typedef struct
{
   char  *s;
   size_t n;
} text_buf;

static int put(text_buf *b, const char *s, size_t n)
{
   if (b->n + n > USHD_SOURCE_MAX)
      return -1;
   memcpy(b->s + b->n, s, n);
   b->n += n;
   b->s[b->n] = '\0';
   return 0;
}

static int expand(const char *dir, const char *name, text_buf *b, int depth,
                  char *why, size_t whylen)
{
   char path[PATH_CAP], *text;
   const char *p;
   int rc = -1;
   if (depth > 8)
   {
      snprintf(why, whylen, "include_too_deep");
      return -1;
   }
   if (join(path, sizeof(path), dir, name) != 0 ||
       !(text = slurp(path, USHD_SOURCE_MAX)))
   {
      snprintf(why, whylen, depth ? "include_missing" : "cannot_read");
      return -1;
   }
   for (p = text; *p; )
   {
      const char *e = strchr(p, '\n'), *s = p;
      size_t line = e ? (size_t)(e - p) + 1 : strlen(p);
      char inc[USHD_NAME], full[USHD_NAME];
      int got = 0;
      while (*s == ' ' || *s == '\t')
         s++;
      if (*s == '#')
      {
         for (s++; *s == ' ' || *s == '\t'; )
            s++;
         if (!strncmp(s, "include", 7))
         {
            for (s += 7; *s == ' ' || *s == '\t'; )
               s++;
            if (*s == '"' && sscanf(s, "\"%159[^\"\r\n]\"", inc) == 1)
               got = 1;
         }
      }
      if (got)
      {
         if (resolve(name, inc, full, sizeof(full)) != 0)
         {
            snprintf(why, whylen, "include_outside");
            goto done;
         }
         if (expand(dir, full, b, depth + 1, why, whylen) != 0 ||
             put(b, "\n", 1) != 0)
            goto done;
      }
      else if (put(b, p, line) != 0)
      {
         snprintf(why, whylen, "too_large");
         goto done;
      }
      p += line;
   }
   rc = 0;
done:
   free(text);
   return rc;
}

char *ushd_load(const char *dir, const char *name, int *linear, char *why,
                size_t whylen)
{
   char cg[USHD_NAME];
   text_buf b = { NULL, 0 };
   *linear = 0;
   if (ends_with(name, ".cgp"))
   {
      if (!preset_read(dir, name, cg, sizeof(cg), linear))
      {
         snprintf(why, whylen, "bad_preset");
         return NULL;
      }
      name = cg;
   }
   if (!(b.s = (char *)malloc(USHD_SOURCE_MAX + 1)))
   {
      snprintf(why, whylen, "no_memory");
      return NULL;
   }
   b.s[0] = '\0';
   if (expand(dir, name, &b, 0, why, whylen) != 0)
   {
      free(b.s);
      return NULL;
   }
   return b.s;
}

/* ---- the list ------------------------------------------------------------ */

static void add(ushd_list *l, const char *name)
{
   if (l->count < USHD_MAX)
      snprintf(l->item[l->count++].name, USHD_NAME, "%s", name);
   else
      l->skipped++;
}

/* Archives first (their folders are walked with the rest). */
static void unpack_new(const char *dir, ushd_list *l)
{
   DIR *d = opendir(dir);
   struct dirent *e;
   if (!d)
      return;
   while ((e = readdir(d)))
   {
      char zip[PATH_CAP], to[PATH_CAP];
      size_t n;
      if (e->d_name[0] == '.' || !ends_with(e->d_name, ".zip") ||
          join(zip, sizeof(zip), dir, e->d_name) != 0)
         continue;
      snprintf(to, sizeof(to), "%s", zip);
      n = strlen(to);
      to[n - 4] = '\0';
      if (is_dir(to))
         continue;                 /* unpacked before */
      if (su_unpack(zip, to) >= 0)
         l->unpacked++;
      else
         l->bad_zips++;
   }
   closedir(d);
}

static void walk(const char *dir, const char *rel, int depth, ushd_list *l,
                 int presets)
{
   char path[PATH_CAP];
   DIR *d;
   struct dirent *e;
   if (depth > DEPTH_MAX || join(path, sizeof(path), dir, rel) != 0)
      return;
   if (!(d = opendir(*rel ? path : dir)))
      return;
   while ((e = readdir(d)) && l->count < USHD_MAX)
   {
      char name[USHD_NAME], full[PATH_CAP];
      if (e->d_name[0] == '.' || join(name, sizeof(name), rel, e->d_name) != 0 ||
          join(full, sizeof(full), dir, name) != 0)
         continue;
      if (is_dir(full))
         walk(dir, name, depth + 1, l, presets);
      else if (presets && ends_with(name, ".cgp"))
      {
         char cg[USHD_NAME];
         if (preset_read(dir, name, cg, sizeof(cg), NULL))
            add(l, name);
         else
            l->skipped++;
      }
      else if (!presets && ends_with(name, ".cg"))
      {
         char *text = slurp(full, USHD_SOURCE_MAX), cg[USHD_NAME];
         int k, named = 0;
         for (k = 0; k < l->count && !named; k++)
            named = ends_with(l->item[k].name, ".cgp") &&
                    preset_read(dir, l->item[k].name, cg, sizeof(cg), NULL) &&
                    !strcmp(cg, name);
         /* a file without the two entry points is an include, not a shader */
         if (!named && text && strstr(text, "main_vertex") &&
             strstr(text, "main_fragment"))
            add(l, name);
         free(text);
      }
   }
   closedir(d);
}

static int by_name(const void *a, const void *b)
{
   const char *x = ((const ushd_item *)a)->name, *y = ((const ushd_item *)b)->name;
   for (; *x && *y; x++, y++)
   {
      int d = tolower((unsigned char)*x) - tolower((unsigned char)*y);
      if (d)
         return d;
   }
   return (unsigned char)*x - (unsigned char)*y;
}

void ushd_scan(const char *dir, ushd_list *out)
{
   memset(out, 0, sizeof(*out));
   mkdir(dir, 0777);
   unpack_new(dir, out);
   walk(dir, "", 0, out, 1);      /* presets first: they name their .cg */
   walk(dir, "", 0, out, 0);
   qsort(out->item, (size_t)out->count, sizeof(out->item[0]), by_name);
}

int ushd_find(const ushd_list *l, const char *name)
{
   int i;
   for (i = 0; i < l->count; i++)
      if (!strcmp(l->item[i].name, name))
         return i;
   return -1;
}
