/* ss_client.c -- see ss_client.h. */
#include "ss_client.h"
#include "cartart.h"
#include "cover_custom.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>

#include "ra_http.h"

/* The software's own login: the console's build makes ss_login_gen.h from
 * SS_DEVID / SS_DEVPASS (tools/ss/scramble_login.py).  The twin has none. */
#ifdef SS_LOGIN_GEN
#include "ss_login_gen.h"
#else
static void ss_builtin_login(char *id, size_t idcap, char *pw, size_t pwcap)
{
   (void)idcap;
   (void)pwcap;
   id[0] = pw[0] = '\0';
}
#endif
#define SS_API   "https://api.screenscraper.fr/api2/jeuInfos.php"
#define SS_API_SEARCH "https://api.screenscraper.fr/api2/jeuRecherche.php"
#define SS_SOFT  "RetroAdhoc"
/* ScreenScraper's system ids, by fe_console_t: GBA, GB, GBC, SNES, NES,
 * WonderSwan (Color is 46), Mega Drive, Master System, Game Gear, SG-1000,
 * Sega CD. */
static const int SS_SYSTEM[] = { 12, 9, 10, 4, 3, 45, 1, 2, 21, 109, 20 };
#define SS_CONSOLES ((int)(sizeof(SS_SYSTEM) / sizeof(SS_SYSTEM[0])))
#define SS_CONSOLE_WSWAN 5
#define SS_CONSOLE_SCD   10

int ss_system_id(int console, const char *name)
{
   size_t n = name ? strlen(name) : 0;
   if (console < 0 || console >= SS_CONSOLES)
      return 0;
   if (console == SS_CONSOLE_WSWAN && n > 4 && name[n - 4] == '.' &&
       tolower((unsigned char)name[n - 3]) == 'w' &&
       tolower((unsigned char)name[n - 2]) == 's' &&
       tolower((unsigned char)name[n - 1]) == 'c')
      return 46;
   return SS_SYSTEM[console];
}

enum { ST_IDLE = 0, ST_HASH, ST_INFO, ST_NEXT, ST_DL, ST_SEARCH };
enum { K_BOX = 0, K_TITLE, K_VIDEO, K_CART, K_N };

static struct
{
   char devid[48], devpass[48], user[48], pass[48];
   int  state, console, got, result;      /* result: 0 none, else SS_DONE/FAILED, once */
   int  kind;                              /* the one being fetched */
   char root[512], path[600], name[256], stem[256], md5[40];
   char url[K_N][700], fmt[K_N][8];
   char note[160];
   char detail[96];                        /* the last HTTP answer's own note, for the log */
   char gameid[16];                        /* a game picked from a search, or "" */
   ss_hit hits[SS_HITS_MAX];
   int  nhits;
   char *json;                             /* the record, kept for the picks */
   int  cart_only;                         /* ss_cart: no toasts            */
   int  refused;                           /* quota or login: stop asking   */
   char cart_file[1100];                   /* the cartridge picture written */
   int  sticker;                           /* K_CART is the sticker alone   */
   char cart_stem[256];                    /* the list's name for the game  */
   int  answered;                          /* about the cartridge           */
   int  desc_only;                         /* ss_desc                       */
   char lang[8];                           /* the synopsis wanted           */
} S;

/* The user's own login lives in <root>/screenscraper.txt (two lines). */
static void login_path(const char *root, char *out, size_t cap)
{
   snprintf(out, cap, "%s/screenscraper.txt", root);
}

void ss_login_load(const char *root)
{
   char path[600], a[48] = "", b[48] = "";
   FILE *f;
   login_path(root, path, sizeof(path));
   f = fopen(path, "r");
   if (!f)
      return;
   if (fgets(a, sizeof(a), f))
      a[strcspn(a, "\r\n")] = '\0';
   if (fgets(b, sizeof(b), f))
      b[strcspn(b, "\r\n")] = '\0';
   fclose(f);
   snprintf(S.user, sizeof(S.user), "%s", a);
   snprintf(S.pass, sizeof(S.pass), "%s", b);
}

int ss_login_set(const char *root, const char *user, const char *pass)
{
   char path[600];
   FILE *f;
   snprintf(S.user, sizeof(S.user), "%s", user ? user : "");
   snprintf(S.pass, sizeof(S.pass), "%s", pass ? pass : "");
   login_path(root, path, sizeof(path));
   if (!S.user[0])
   {
      remove(path);
      return 0;
   }
   f = fopen(path, "w");
   if (!f)
      return -1;
   fprintf(f, "%s\n%s\n", S.user, S.pass);
   return fclose(f) == 0 ? 0 : -1;
}

int ss_login_name(char *out, size_t cap)
{
   snprintf(out, cap, "%s", S.user);
   return S.user[0] != '\0';
}

void ss_config(const char *devid, const char *devpass, const char *user,
               const char *pass)
{
   char id[48], pw[48];
   ss_builtin_login(id, sizeof(id), pw, sizeof(pw));
   snprintf(S.devid, sizeof(S.devid), "%s", devid && *devid ? devid : id);
   snprintf(S.devpass, sizeof(S.devpass), "%s",
            devpass && *devpass ? devpass : pw);
   if (user && *user)
   {
      snprintf(S.user, sizeof(S.user), "%s", user);
      snprintf(S.pass, sizeof(S.pass), "%s", pass ? pass : "");
   }
}

int ss_configured(void) { return S.devid[0] && S.devpass[0]; }
int ss_busy(void) { return S.state != ST_IDLE; }

void ss_urlenc(const char *s, char *out, size_t cap)
{
   static const char hex[] = "0123456789ABCDEF";
   size_t n = 0;
   for (; *s && n + 4 < cap; s++)
   {
      unsigned char c = (unsigned char)*s;
      if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~')
         out[n++] = (char)c;
      else
      {
         out[n++] = '%';
         out[n++] = hex[c >> 4];
         out[n++] = hex[c & 15];
      }
   }
   out[n] = '\0';
}

/* ---- a small, forgiving JSON reader: strings of flat objects only -------------- */

/* The string value of "key" inside [a, b); 1 and unescaped into out. */
static int jstr(const char *a, const char *b, const char *key, char *out,
                size_t cap)
{
   char pat[40];
   const char *p = a;
   size_t n = 0;
   snprintf(pat, sizeof(pat), "\"%s\"", key);
   for (;;)
   {
      p = strstr(p, pat);
      if (!p || p >= b)
         return 0;
      p += strlen(pat);
      while (p < b && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r'))
         p++;
      if (p < b && *p == ':')
         break;
   }
   p++;
   while (p < b && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r'))
      p++;
   if (p >= b || *p != '"')
      return 0;
   for (p++; p < b && *p != '"' && n + 1 < cap; p++)
   {
      if (*p == '\\' && p + 1 < b)
      {
         p++;
         if (*p == 'u' && p + 4 < b)
         {
            unsigned v = 0;
            int k;
            for (k = 1; k <= 4; k++)
               v = v * 16 + (unsigned)(isdigit((unsigned char)p[k])
                    ? p[k] - '0' : (tolower((unsigned char)p[k]) - 'a' + 10));
            p += 4;
            out[n++] = v < 128 ? (char)v : '?';
         }
         else
            out[n++] = *p == 'n' ? '\n' : *p;      /* \/ \\ \" */
      }
      else
         out[n++] = *p;
   }
   out[n] = '\0';
   return 1;
}

static const char *skip_nested(const char *o);

static size_t u8_put(char *out, size_t n, size_t cap, unsigned c)
{
   unsigned char b[4];
   int k, i;
   if (c < 0x80) b[0] = c, k = 1;
   else if (c < 0x800) b[0] = 0xC0 | c >> 6, b[1] = 0x80 | (c & 63), k = 2;
   else if (c < 0x10000)
      b[0] = 0xE0 | c >> 12, b[1] = 0x80 | (c >> 6 & 63),
      b[2] = 0x80 | (c & 63), k = 3;
   else
      b[0] = 0xF0 | c >> 18, b[1] = 0x80 | (c >> 12 & 63),
      b[2] = 0x80 | (c >> 6 & 63), b[3] = 0x80 | (c & 63), k = 4;
   if (n + (size_t)k + 1 > cap)
      return n;
   for (i = 0; i < k; i++)
      out[n++] = (char)b[i];
   return n;
}

static unsigned hex4(const char *p)
{
   unsigned v = 0;
   int k;
   for (k = 0; k < 4 && isxdigit((unsigned char)p[k]); k++)
      v = v * 16 + (unsigned)(isdigit((unsigned char)p[k])
           ? p[k] - '0' : (tolower((unsigned char)p[k]) - 'a' + 10));
   return v;
}

/* &amp; &quot; &#039; and their like, in place */
static void unentity(char *s)
{
   static const struct { const char *name; char c; } E[] = {
      { "&amp;", '&' }, { "&quot;", '"' }, { "&apos;", '\'' },
      { "&lt;", '<' }, { "&gt;", '>' }, { "&nbsp;", ' ' } };
   char *r = s, *w = s;
   while (*r)
   {
      int i, done = 0;
      if (*r == '&')
      {
         for (i = 0; i < 6 && !done; i++)
         {
            size_t n = strlen(E[i].name);
            if (!strncmp(r, E[i].name, n))
               *w++ = E[i].c, r += n, done = 1;
         }
         if (!done && r[1] == '#')
         {
            char *end;
            unsigned long c = r[2] == 'x' ? strtoul(r + 3, &end, 16)
                                          : strtoul(r + 2, &end, 10);
            /* (an entity is longer than its UTF-8: never past r) */
            if (*end == ';' && c >= 32 && c < 0x110000)
            {
               w += u8_put(w, 0, 5, (unsigned)c);
               r = end + 1;
               done = 1;
            }
         }
      }
      if (!done)
         *w++ = *r++;
   }
   *w = '\0';
}

int ss_json_text(const char *a, const char *b, const char *key, char *out,
                 size_t cap)
{
   char pat[40];
   const char *p = a;
   size_t n = 0;
   if (!cap)
      return 0;
   out[0] = '\0';
   snprintf(pat, sizeof(pat), "\"%s\"", key);
   for (;;)
   {
      p = strstr(p, pat);
      if (!p || p >= b)
         return 0;
      p += strlen(pat);
      while (p < b && isspace((unsigned char)*p))
         p++;
      if (p < b && *p == ':')
         break;
   }
   for (p++; p < b && isspace((unsigned char)*p); p++)
      ;
   if (p >= b || *p != '"')
      return 0;
   for (p++; p < b && *p != '"' && n + 1 < cap; p++)
   {
      unsigned c;
      if (*p != '\\' || p + 1 >= b)
      {
         out[n++] = *p;                       /* UTF-8 passes through */
         continue;
      }
      p++;
      if (*p == 'u' && p + 4 < b)
      {
         c = hex4(p + 1);
         p += 4;
         if (c >= 0xD800 && c < 0xDC00 && p + 6 < b && p[1] == '\\' &&
             p[2] == 'u')
         {
            c = 0x10000 + ((c - 0xD800) << 10) + (hex4(p + 3) - 0xDC00);
            p += 6;
         }
         n = u8_put(out, n, cap, c);
      }
      else if (*p == 'n')
         out[n++] = '\n';
      else if (*p == 'r')
         ;
      else
         out[n++] = *p == 't' ? ' ' : *p;
   }
   /* a text cut by `cap` does not end in half a character */
   {
      size_t i = n;
      while (i && ((unsigned char)out[i - 1] & 0xC0) == 0x80)
         i--;
      if (i && (unsigned char)out[i - 1] >= 0xC0)
      {
         unsigned char h = (unsigned char)out[i - 1];
         size_t want = h >= 0xF0 ? 4 : h >= 0xE0 ? 3 : 2;
         if (n - (i - 1) < want)
            n = i - 1;
      }
   }
   out[n] = '\0';
   unentity(out);
   return 1;
}

/* <root>/desc/<name>.txt from response.jeu.synopsis: the language wanted,
 * else English, else the first there is. */
static void save_desc(const char *json)
{
   const char *a = strstr(json, "\"synopsis\""), *end;
   static char text[8192], best[8192];
   char path[1100], lang[8], got[8] = "";
   int rank, top = 99;
   FILE *f;
   if (!a || !(a = strchr(a, '[')) || !(end = skip_nested(a)))
      return;
   for (a++; a < end;)
   {
      const char *o = strchr(a, '{'), *e;
      if (!o || o >= end || !(e = skip_nested(o)))
         break;
      a = e + 1;
      if (!ss_json_text(o, e, "text", text, sizeof(text)) || !text[0])
         continue;
      if (!ss_json_text(o, e, "langue", lang, sizeof(lang)))
         lang[0] = '\0';
      rank = !strcmp(lang, S.lang) ? 0 : !strcmp(lang, "en") ? 1 : 2;
      if (rank < top)
      {
         top = rank;
         snprintf(best, sizeof(best), "%s", text);
         snprintf(got, sizeof(got), "%s", lang);
      }
   }
   if (top == 99)
      return;
   snprintf(path, sizeof(path), "%s/desc", S.root);
   mkdir(path, 0777);
   snprintf(path, sizeof(path), "%s/desc/%s.txt", S.root, S.cart_stem);
   f = fopen(path, "w");
   if (!f)
      return;
   fprintf(f, "%s\n%s\n", got, best);
   fclose(f);
}

static int pick_media(const char *json, const char *type,
                      const char *const *REG, char *url, size_t ucap,
                      char *fmt, size_t fcap)
{
   const char *m = strstr(json, "\"medias\"");
   int best = 99;
   if (!m)
      return 0;
   m = strchr(m, '[');
   if (!m)
      return 0;
   url[0] = fmt[0] = '\0';
   for (m++; *m && *m != ']';)
   {
      const char *o = strchr(m, '{'), *e;
      char t[40], r[16], u[700], f[8];
      int rank, i;
      if (!o)
         break;
      e = strchr(o, '}');
      if (!e)
         break;
      m = e + 1;
      if (!jstr(o, e, "type", t, sizeof(t)) || strcmp(t, type) ||
          !jstr(o, e, "url", u, sizeof(u)))
         continue;
      if (!jstr(o, e, "region", r, sizeof(r)))
         r[0] = '\0';
      if (!jstr(o, e, "format", f, sizeof(f)))
         snprintf(f, sizeof(f), "%s", strcmp(type, "video") ? "png" : "mp4");
      rank = 50;
      for (i = 0; REG[i]; i++)
         if (!strcmp(r, REG[i]))
         {
            rank = i;
            break;
         }
      if (rank < best)
      {
         best = rank;
         snprintf(url, ucap, "%s", u);
         snprintf(fmt, fcap, "%s", f);
      }
   }
   return url[0] != '\0';
}

int ss_pick_media(const char *json, const char *type, char *url, size_t ucap,
                  char *fmt, size_t fcap)
{
   return pick_media(json, type, cartart_ss_regions(CART_REG_NONE), url, ucap,
                     fmt, fcap);
}

/* A sticker's scan can be larger than the list decodes; ScreenScraper's media
 * script scales it down when asked. */
static void ss_limit_size(char *url, size_t cap)
{
   const size_t n = strlen(url);
   if (strstr(url, "mediaJeu.php?") && n + 32 < cap)
      snprintf(url + n, cap - n, "&maxwidth=600&maxheight=600");
}

/* <root>/carts/label/<stem>.none says the server has no cartridge sticker, so
 * the list does not ask again. */
static void cart_note(int none)
{
   char path[1100];
   snprintf(path, sizeof(path), "%s/carts", S.root);
   mkdir(path, 0777);
   snprintf(path, sizeof(path), "%s/carts/label", S.root);
   mkdir(path, 0777);
   snprintf(path, sizeof(path), "%s/carts/label/%s.none", S.root, S.cart_stem);
   S.answered = 1;
   if (none)
   {
      FILE *f = fopen(path, "w");
      if (f)
         fclose(f);
   }
   else
      remove(path);
}

/* ---- the job -------------------------------------------------------------------- */

static void finish(int result, const char *note)
{
   free(S.json);
   S.json = NULL;
   S.state = ST_IDLE;
   S.result = result;
   snprintf(S.note, sizeof(S.note), "%s", note);
}

static int submit_info(void);

/* What every new job clears.  `name` is the ROM's file name. */
static void job_new(const char *root, const char *path, const char *name,
                    int console)
{
   char *dot;
   memset(S.url, 0, sizeof(S.url));
   memset(S.fmt, 0, sizeof(S.fmt));
   S.got = 0;
   S.result = 0;
   S.nhits = 0;
   S.cart_only = 0;
   S.desc_only = 0;
   S.sticker = 0;
   S.refused = 0;
   S.cart_file[0] = '\0';
   S.answered = 0;
   S.gameid[0] = '\0';
   S.md5[0] = '\0';
   S.console = console;
   snprintf(S.root, sizeof(S.root), "%s", root);
   snprintf(S.path, sizeof(S.path), "%s", path ? path : "");
   snprintf(S.name, sizeof(S.name), "%s", name);
   snprintf(S.stem, sizeof(S.stem), "%s", name);
   dot = strrchr(S.stem, '.');
   if (dot)
      *dot = '\0';
   snprintf(S.cart_stem, sizeof(S.cart_stem), "%s", S.stem);
}

static int begin(const char *root, const char *path, const char *name,
                 int console, int cart_only)
{
   if (S.state != ST_IDLE || !root || !path || !name || console < 0 ||
       console >= SS_CONSOLES || !ss_configured())
      return -1;
   job_new(root, path, name, console);
   /* a disc image is hundreds of megabytes: it is known by its name */
   if (console == SS_CONSOLE_SCD)
   {
      if (submit_info() != 0)
         return -1;
      S.state = ST_INFO;
   }
   else
   {
      if (ra_http_hash_file(path) != 0)
         return -1;
      S.state = ST_HASH;
   }
   S.cart_only = cart_only;
   snprintf(S.note, sizeof(S.note), "Looking the game up...");
   return 0;
}

int ss_start(const char *root, const char *path, const char *name,
             int console)
{
   return begin(root, path, name, console, 0);
}

int ss_cart(const char *root, const char *path, const char *name, int console)
{
   return begin(root, path, name, console, 1);
}

void ss_cart_name(const char *stem)
{
   if (stem && *stem)
      snprintf(S.cart_stem, sizeof(S.cart_stem), "%s", stem);
}

int ss_answered(void) { return S.answered; }

int ss_desc(const char *root, const char *path, const char *name, int console)
{
   if (begin(root, path, name, console, 0) != 0)
      return -1;
   S.desc_only = 1;
   return 0;
}

void ss_desc_lang(const char *lang)
{
   snprintf(S.lang, sizeof(S.lang), "%s", lang ? lang : "en");
}

int ss_quiet(void) { return S.cart_only || S.desc_only; }
int ss_refused(void) { return S.refused; }
const char *ss_cart_file(void) { return S.cart_file; }

void ss_drop_quiet(void)
{
   if (S.state == ST_IDLE || !ss_quiet())
      return;
   ra_http_discard();
   free(S.json);
   S.json = NULL;
   S.state = ST_IDLE;
   S.result = 0;
}

/* ---- search ----------------------------------------------------------------- */

/* The end of the {...} or [...] that starts at `o` (strings skipped); NULL if
 * it never closes. */
static const char *skip_nested(const char *o)
{
   int depth = 0, in = 0;
   for (; *o; o++)
   {
      if (in)
      {
         if (*o == '\\' && o[1])
            o++;
         else if (*o == '"')
            in = 0;
         continue;
      }
      if (*o == '"')
         in = 1;
      else if (*o == '{' || *o == '[')
         depth++;
      else if ((*o == '}' || *o == ']') && --depth == 0)
         return o;
   }
   return NULL;
}

int ss_parse_search(const char *json, ss_hit *out, int max)
{
   static const char *const REG[] = { "us", "wor", "eu", "ss", "jp", NULL };
   const char *a = strstr(json, "\"jeux\"");
   int n = 0;
   if (!a || !(a = strchr(a, '[')))
      return 0;
   for (a++; *a && *a != ']' && n < max;)
   {
      const char *o = strchr(a, '{'), *e, *nm;
      ss_hit h;
      int best = 99;
      if (!o)
         break;
      e = skip_nested(o);
      if (!e)
         break;
      a = e + 1;
      memset(&h, 0, sizeof(h));
      /* "id" is the object's own first key, before "noms" */
      nm = strstr(o, "\"noms\"");
      if (!jstr(o, nm && nm < e ? nm : e, "id", h.id, sizeof(h.id)) || !h.id[0])
         continue;
      if (nm && nm < e && (nm = strchr(nm, '[')))
      {
         const char *ne = skip_nested(nm), *q = nm + 1;
         while (ne && q < ne)
         {
            const char *no = strchr(q, '{'), *nn;
            char r[16], t[96];
            int rank, i;
            if (!no || no >= ne)
               break;
            nn = skip_nested(no);
            if (!nn)
               break;
            q = nn + 1;
            if (!jstr(no, nn, "text", t, sizeof(t)))
               continue;
            if (!jstr(no, nn, "region", r, sizeof(r)))
               r[0] = '\0';
            rank = 50;
            for (i = 0; REG[i]; i++)
               if (!strcmp(r, REG[i]))
               {
                  rank = i;
                  break;
               }
            if (rank < best)
            {
               best = rank;
               snprintf(h.name, sizeof(h.name), "%s", t);
            }
         }
      }
      if (!h.name[0])
         snprintf(h.name, sizeof(h.name), "(game %s)", h.id);
      out[n++] = h;
   }
   return n;
}

static int submit_search(const char *query)
{
   char q[300], url[1200], dev[120], usr[200];
   char *p;
   ss_urlenc(query, q, sizeof(q));
   ss_urlenc(S.devid, dev, sizeof(dev));
   snprintf(url, sizeof(url), "%s?devid=%s&devpassword=",
            SS_API_SEARCH, dev);
   p = url + strlen(url);
   ss_urlenc(S.devpass, p, sizeof(url) - (size_t)(p - url));
   p = url + strlen(url);
   snprintf(p, sizeof(url) - (size_t)(p - url),
            "&softname=%s&output=json&systemeid=%d&recherche=%s", SS_SOFT,
            ss_system_id(S.console, S.name), q);
   if (S.user[0])
   {
      p = url + strlen(url);
      ss_urlenc(S.user, usr, sizeof(usr));
      snprintf(p, sizeof(url) - (size_t)(p - url), "&ssid=%s&sspassword=", usr);
      p = url + strlen(url);
      ss_urlenc(S.pass, p, sizeof(url) - (size_t)(p - url));
   }
   return ra_http_submit(url, NULL, NULL);
}

int ss_search(const char *root, const char *path, const char *name,
              int console, const char *query)
{
   if (S.state != ST_IDLE || !root || !name || !query || !*query ||
       console < 0 || console >= SS_CONSOLES || !ss_configured())
      return -1;
   job_new(root, path, name, console);
   if (submit_search(query) != 0)
      return -1;
   S.state = ST_SEARCH;
   snprintf(S.note, sizeof(S.note), "Searching ScreenScraper...");
   return 0;
}

int ss_hits(const ss_hit **h)
{
   if (h)
      *h = S.hits;
   return S.nhits;
}

int ss_pick(int i)
{
   if (S.state != ST_IDLE || i < 0 || i >= S.nhits)
      return -1;
   snprintf(S.gameid, sizeof(S.gameid), "%s", S.hits[i].id);
   S.md5[0] = '\0';
   if (submit_info() != 0)
      return -1;
   S.state = ST_INFO;
   snprintf(S.note, sizeof(S.note), "Looking the game up...");
   return 0;
}

static const char *const DIR[K_N] = { "boxart", "titles", "videos",
                                      "carts/ss" };

static const char *dir_of(int kind)
{
   return kind == K_CART && S.sticker ? "carts/label" : DIR[kind];
}

static int submit_info(void)
{
   char nm[600], url[1400], dev[120], usr[200];
   char *p;
   ss_urlenc(S.name, nm, sizeof(nm));
   ss_urlenc(S.devid, dev, sizeof(dev));
   snprintf(url, sizeof(url),
            "%s?devid=%s&devpassword=", SS_API, dev);
   p = url + strlen(url);
   ss_urlenc(S.devpass, p, sizeof(url) - (size_t)(p - url));
   p = url + strlen(url);
   if (S.gameid[0])
      snprintf(p, sizeof(url) - (size_t)(p - url),
               "&softname=%s&output=json&systemeid=%d&gameid=%s", SS_SOFT,
               ss_system_id(S.console, S.name), S.gameid);
   else
      snprintf(p, sizeof(url) - (size_t)(p - url),
               "&softname=%s&output=json&systemeid=%d&romnom=%s", SS_SOFT,
               ss_system_id(S.console, S.name), nm);
   if (S.md5[0])
   {
      p = url + strlen(url);
      snprintf(p, sizeof(url) - (size_t)(p - url), "&md5=%s", S.md5);
   }
   if (S.user[0])
   {
      p = url + strlen(url);
      ss_urlenc(S.user, usr, sizeof(usr));
      snprintf(p, sizeof(url) - (size_t)(p - url), "&ssid=%s&sspassword=", usr);
      p = url + strlen(url);
      ss_urlenc(S.pass, p, sizeof(url) - (size_t)(p - url));
   }
   return ra_http_submit(url, NULL, NULL);
}

/* The next wanted file after S.kind, or the end. */
static void next_download(void)
{
   static const char *const LABEL[K_N] = { "cover", "title screen", "video",
                                           "cartridge" };
   while (++S.kind < K_N)
   {
      char path[1100], dir[800];
      if (!S.url[S.kind][0])
         continue;
      if (S.kind == K_CART)
      {
         snprintf(dir, sizeof(dir), "%s/carts", S.root);
         mkdir(dir, 0777);
      }
      snprintf(dir, sizeof(dir), "%s/%s", S.root, dir_of(S.kind));
      mkdir(dir, 0777);
      snprintf(path, sizeof(path), "%s/%s.%s", dir,
               S.kind == K_CART ? S.cart_stem : S.stem, S.fmt[S.kind]);
      if (S.kind == K_BOX)
      {
         /* the cover goes through cover_custom.c (scaled, kept as the
          * player's own, the thumbnail made again): the file is a stage */
         snprintf(dir, sizeof(dir), "%s/cache", S.root);
         mkdir(dir, 0777);
         snprintf(path, sizeof(path), "%s/ss_cover.%s", dir, S.fmt[S.kind]);
      }
      if (ra_http_download(S.url[S.kind], path) == 0)
      {
         S.state = ST_DL;
         snprintf(S.note, sizeof(S.note), "Downloading the %s...",
                  LABEL[S.kind]);
         return;
      }
   }
   if (!S.got)
      finish(SS_FAILED, "ScreenScraper has nothing for this game");
   else if (S.cart_only)
      finish(SS_DONE, "Cartridge picture saved");
   else
      finish(SS_DONE, (S.got & 4) ? "Scraped: cover, title and video"
                                  : "Scraped from ScreenScraper");
}

int ss_pump(char *msg, size_t cap, int *got)
{
   ra_http_res r;
   int rc = SS_WORKING;
   if (got)
      *got = S.got;
   if (S.result)
   {
      rc = S.result;
      S.result = 0;
      snprintf(msg, cap, "%s", S.note);
      return rc;
   }
   if (S.state == ST_IDLE)
   {
      snprintf(msg, cap, "%s", S.note);
      return SS_IDLE;
   }
   if (ra_http_take(&r))
   {
      snprintf(S.detail, sizeof(S.detail), "status=%d %s", r.status, r.note);
      if (S.state == ST_HASH)
      {
         /* status 0 and the 32 hex digits in `note`, or -1: unreadable file */
         if (r.status == 0 && strlen(r.note) == 32)
            snprintf(S.md5, sizeof(S.md5), "%s", r.note);
         free(r.body);
         if (submit_info() != 0)
            finish(SS_FAILED, "Network busy, try again");
         else
            S.state = ST_INFO;
      }
      else if (S.state == ST_SEARCH)
      {
         if (r.status == 200 && r.body)
            S.nhits = ss_parse_search(r.body, S.hits, SS_HITS_MAX);
         if (S.nhits > 0)
         {
            free(r.body);
            S.state = ST_IDLE;
            S.result = SS_FOUND;
            snprintf(S.note, sizeof(S.note), "%d games found", S.nhits);
         }
         else
         {
            const char *why = r.status == RA_HTTP_RETRY
                                 ? "No connection to ScreenScraper"
                              : r.status == 403 ? "ScreenScraper refused the login"
                              : r.status == 430 || r.status == 431
                                 ? "ScreenScraper: daily limit reached"
                                 : "Nothing found for that name";
            free(r.body);
            finish(SS_FAILED, why);
         }
      }
      else if (S.state == ST_INFO)
      {
         if (r.status == 200 && r.body)
            save_desc(r.body);
         if (S.desc_only && r.status == 200 && r.body)
         {
            free(r.body);
            finish(SS_DONE, "Done");
         }
         else if (r.status == 200 && r.body && strstr(r.body, "\"medias\""))
         {
            static const char *const T[K_CART][2] = {
               { "box-2D", NULL }, { "sstitle", NULL },
               { "video-normalized", "video" } };
            int k, i;
            for (k = 0; k < K_CART && !S.cart_only; k++)
               for (i = 0; i < 2 && T[k][i] && !S.url[k][0]; i++)
                  ss_pick_media(r.body, T[k][i], S.url[k], sizeof(S.url[k]),
                                S.fmt[k], sizeof(S.fmt[k]));
            /* the cartridge's (or disc's) sticker in the region the file's
             * name says; a whole cartridge for a game with no sticker */
            {
               const char *const *reg =
                  cartart_ss_regions(cartart_region(S.cart_stem));
               S.sticker = pick_media(r.body, "support-texture", reg,
                                      S.url[K_CART], sizeof(S.url[K_CART]),
                                      S.fmt[K_CART], sizeof(S.fmt[K_CART]));
               if (S.sticker)
                  ss_limit_size(S.url[K_CART], sizeof(S.url[K_CART]));
               else if (!pick_media(r.body, "support-2D", reg,
                                    S.url[K_CART], sizeof(S.url[K_CART]),
                                    S.fmt[K_CART], sizeof(S.fmt[K_CART])))
                  cart_note(1);
            }
            free(r.body);
            S.kind = -1;
            next_download();
         }
         else
         {
            const char *why =
               r.status == RA_HTTP_RETRY ? "No connection to ScreenScraper"
             : r.status == 404 ? "ScreenScraper does not know this game"
             : r.status == 401 ? "ScreenScraper API is closed to this account"
             : r.status == 403 ? "ScreenScraper refused the login"
             : r.status == 423 ? "ScreenScraper is offline"
             : r.status == 426 ? "ScreenScraper blocked this version"
             : r.status == 429 ? "ScreenScraper: too many requests"
             : r.status == 430 ? "ScreenScraper: daily limit reached"
             : r.status == 431 ? "ScreenScraper: unknown-game limit reached"
             : r.status == 200 ? "ScreenScraper has no pictures for this game"
             : "ScreenScraper answered an error";
            if (r.body && strstr(r.body, "Erreur de login"))
               why = "ScreenScraper refused the login";
            S.refused = r.status == 401 || r.status == 403 ||
                        r.status == 426 || r.status == 429 ||
                        r.status == 430 || r.status == 431 ||
                        (r.body && strstr(r.body, "Erreur de login"));
            /* the server answered: it does not know the game */
            if (r.status == 404 || (r.status == 200 && r.body))
               cart_note(1);
            free(r.body);
            finish(SS_FAILED, why);
         }
      }
      else if (S.state == ST_DL)
      {
         if (r.status == 200 && S.kind == K_BOX)
         {
            char tmp[1100], why[80];
            snprintf(tmp, sizeof(tmp), "%s/cache/ss_cover.%s", S.root,
                     S.fmt[K_BOX]);
            if (cover_set_file(S.stem, tmp, why, sizeof(why)) == 0)
               S.got |= 1 << S.kind;
            remove(tmp);
         }
         else if (r.status == 200)
         {
            S.got |= 1 << S.kind;
            if (S.kind == K_CART)
            {
               snprintf(S.cart_file, sizeof(S.cart_file), "%s/%s/%s.%s",
                        S.root, dir_of(K_CART), S.cart_stem, S.fmt[K_CART]);
               /* a whole cartridge: there was no sticker to ask for */
               cart_note(!S.sticker);
            }
         }
         free(r.body);
         next_download();
      }
      else
         free(r.body);
   }
   if (S.result)
   {
      rc = S.result;
      S.result = 0;
   }
   else if (S.state == ST_IDLE)
      rc = SS_IDLE;
   if (got)
      *got = S.got;
   snprintf(msg, cap, "%s", S.note);
   return rc;
}

const char *ss_detail(void)
{
   return S.detail;
}
