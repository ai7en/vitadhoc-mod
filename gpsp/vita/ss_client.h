/* ss_client.h -- ScreenScraper (https://www.screenscraper.fr) for ONE game.
 *
 * The game list's covers come from the libretro thumbnail server by
 * themselves (artfetch.h).  This is the manual way for a game those do not
 * have, or for what they never do: the cartridge's picture, its title
 * screen, and its video preview, fetched from ScreenScraper's API v2 and
 * written where the list already looks:
 *
 *    boxart/<name>.png|jpg    "box-2D"          (replaces the libretro one)
 *    titles/<name>.png|jpg    "sstitle"
 *    videos/<name>.mp4        "video-normalized", else "video"
 *    carts/label/<name>.png   "support-texture", in the file name's region:
 *                             the cartridge's sticker ("Cartridges" view)
 *    carts/ss/<name>.png      "support-2D", the whole cartridge, only for a
 *                             game with no sticker
 *
 * One request for the game's record (jeuInfos.php: the file's MD5 and name
 * identify it), then one download per picture.  ScreenScraper needs a
 * developer login (devid/devpassword, issued by its forum to a software)
 * and, for more than a trickle, the user's own account.  The software's login
 * is built in scrambled (make SS_DEVID=... SS_DEVPASS=..., or the same
 * environment variables; vita.ini ss_devid / ss_devpass override it) and never
 * shown; the user types their own in Settings >
 * Library > ScreenScraper (kept in screenscraper.txt).
 *
 * Driven from the UI thread, a frame at a time: ss_start, then ss_pump
 * until it stops answering "working".  The HTTP is ra_http.c's thread. */
#ifndef GBADHOC_SS_CLIENT_H
#define GBADHOC_SS_CLIENT_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

void ss_config(const char *devid, const char *devpass, const char *user,
               const char *pass);
/* The user's own login: loaded from / saved to <root>/screenscraper.txt.
 * ss_login_set with an empty user signs out (the file goes). */
void ss_login_load(const char *root);
int  ss_login_set(const char *root, const char *user, const char *pass);
int  ss_login_name(char *out, size_t cap);     /* 1 = a user is set */
/* 1 when a developer login is set (without it the server refuses). */
int  ss_configured(void);
/* Begin one game.  `root` = the data folder, `path` = the ROM's whole path,
 * `name` = its file name with extension, `console` = fe_console_t (all of
 * them).  0 = started; -1 = busy / no login / bad
 * arguments (ss_pump says why). */
int  ss_start(const char *root, const char *path, const char *name,
              int console);
int  ss_busy(void);
/* The cartridge picture alone, for the game the list rests on: like ss_start,
 * but ss_quiet() says so and the UI shows no toasts.  A game the server has
 * no sticker of gets carts/label/<name>.none. */
int  ss_cart(const char *root, const char *path, const char *name,
             int console);
int  ss_quiet(void);
/* The description alone (ScreenScraper's synopsis), for the reader: like
 * ss_start, quiet.  Every answered job saves <root>/desc/<name>.txt: the
 * language's code on the first line, then the text. */
int  ss_desc(const char *root, const char *path, const char *name,
             int console);
/* The synopsis language to keep ("ru", "en", "pt"...); English otherwise. */
void ss_desc_lang(const char *lang);
/* The string value of "key" inside [a, b) of a JSON text, as UTF-8 with the
 * HTML entities of ScreenScraper's texts undone.  1 = found. */
int  ss_json_text(const char *a, const char *b, const char *key, char *out,
                  size_t cap);
/* The list's name for the game under way (what carts/ files it under);
 * by default the file name without its last extension. */
void ss_cart_name(const char *stem);
/* The server said what it has of the cartridge (a picture, or nothing). */
int  ss_answered(void);
/* The last job was refused (login, quota): do not ask on your own again. */
int  ss_refused(void);
/* The cartridge picture the last job wrote, or "". */
const char *ss_cart_file(void);
/* Forget a quiet job under way (a game is starting): the shared HTTP slot
 * must not wait for someone to take its answer. */
void ss_drop_quiet(void);
/* ScreenScraper's system id (`name`: a .wsc is WonderSwan Color); 0 = none. */
int  ss_system_id(int console, const char *name);
enum { SS_IDLE = 0, SS_WORKING = 1, SS_DONE = 2, SS_FOUND = 3, SS_FAILED = -1 };
#define SS_HITS_MAX 30
typedef struct { char id[16]; char name[96]; } ss_hit;
/* Search by name instead of by file: ss_search, then ss_pump until SS_FOUND
 * (ss_hits lists them), then ss_pick(i) to fetch that game's pictures like
 * ss_start does.  `path` may be NULL.  SS_FOUND is returned once. */
int  ss_search(const char *root, const char *path, const char *name,
               int console, const char *query);
int  ss_hits(const ss_hit **h);
int  ss_pick(int i);
/* The last HTTP answer (status and its note), for the log. */
const char *ss_detail(void);
/* Pure: the games of a jeuRecherche answer (best-region name each). */
int  ss_parse_search(const char *json, ss_hit *out, int max);
/* One step.  Returns SS_*; `msg` always holds a line fit for a toast.  SS_DONE
 * and SS_FAILED are each returned once, then SS_IDLE.  `got` (may be NULL)
 * gets a bit set per thing written: 1 cover, 2 title, 4 video, 8 cartridge. */
int  ss_pump(char *msg, size_t cap, int *got);

/* Pure helpers, public for the tests. */
/* The media of `json` that is wanted: copies the url of the best entry of
 * `type` ("box-2D") into url, its format into fmt; 0 = none.  Regions are
 * tried in the order wor, us, eu, ss, jp, then any. */
int  ss_pick_media(const char *json, const char *type, char *url,
                   size_t ucap, char *fmt, size_t fcap);
/* Percent-encoding of s (RFC 3986 unreserved kept). */
void ss_urlenc(const char *s, char *out, size_t cap);

#ifdef __cplusplus
}
#endif

#endif
