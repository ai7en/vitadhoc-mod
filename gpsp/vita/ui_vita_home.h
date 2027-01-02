/* ui_vita_home.h -- VitAdhoc's home screen: the game list as a row of
 * tiles over the focused game's own picture.
 *
 * Included by psp/ui_psp.c under -DVITA after ui_vita_browser.h: it draws
 * with the browser's state (g_roms, the view, favourites, the state shelf)
 * and vstyle.h's native-pixel primitives.  It is the browser's third shell
 * (g_ui_shell == UI_SHELL_HOME, the Vita's default); the browser loop keeps
 * every rule of input it has, and home_remap() only turns the pad's
 * directions round for a row that runs sideways:
 *
 *   LEFT / RIGHT    the previous / next game          (the list's UP / DOWN)
 *   DOWN            the focused game's save states    (the shelf's LEFT)
 *   in the states:  LEFT / RIGHT the slot, UP back    (UP / DOWN, CIRCLE)
 *
 * WHAT IS ON SCREEN, top to bottom
 * BOX ART comes by itself: the cartridges of the list are handed to
 * artfetch.h, which fetches what boxart/ lacks from the libretro thumbnail
 * server over Wi-Fi; a picture that arrives replaces the tile's card or
 * scene (hm_art_arrived).
 *
 *   a top bar       Games / Starred (SELECT), the console in use (TRIANGLE
 *                   drops a list of them all: hm_pick_draw), the
 *                   time and the battery
 *   the row         the focused game large with its name beside it, the
 *                   next ones small; a tile is the game's box art, else the
 *                   last picture of it you saw (scenes/<game>.shot, written
 *                   when a game is left), else a card in the console's colour
 *   behind it all   the focused game's picture, large: hero/ art when there
 *                   is some, else that last picture -- "where you left off"
 *                   -- and, when the row rests on the game a second, the
 *                   last ten seconds you played of it, moving
 *                   (clips/<game>.clip, clip_vita.h), fading back into the
 *                   still at its end and starting again a moment later
 *   the name        large, with what is known about the game as chips --
 *                   and, for a game Wikipedia has an article about, its
 *                   first lines (gamedb.h: bundled, no network needed)
 *   Play, Save states, the star; the buttons' hints
 *   the states      DOWN lifts the page and shows the five slots as cards
 */
#ifndef UI_VITA_HOME_H
#define UI_VITA_HOME_H

#include <math.h>

#include "ui_vita_style.h"
#include "clip_vita.h"
#include "gamedb.h"
#include "artfetch.h"
#include "cartart.h"
#include "menu_load.h"
#include "menu_files_private.h"
#include "plat.h"
#include "ss_client.h"

#define UI_VITA_HOME_ASYNC 1

#define HM_X        44
#define HM_TEX      ML_TILE_EDGE /* a tile's texture edge                    */
#define HM_TILES    16           /* tiles kept                               */
#define HM_TITLE_Y  312
/* (a PSP button no pad of the Vita sends: a tap on the description) */
#define BROWSER_READ_BUTTON (1u << 2)
#define HM_BTN_Y    448
#define HM_BOX_X    552          /* the window with a game's lines, at the  */
#define HM_BOX_Y    276          /* lower right, between the row of tiles   */
#define HM_BOX_W    384          /* and the buttons; the name and the chips */
#define HM_BOX_H    164          /* keep to its left                        */
#define HM_LIFT     272          /* how far DOWN lifts the page              */

typedef struct
{
   menu_load_meta value;
   unsigned epoch, attempts;
   int status;
   uint64_t retry_us;
} hm_meta;
static hm_meta g_hm_meta[BROWSER_MAX];
static unsigned g_hm_epoch[BROWSER_MAX], g_hm_generation = 1;
/* Artwork has its own key, separate from the save-state epoch: a cover that
 * arrives must not drop a game's save metadata or cancel the batch the loader
 * is working on.  Arrivals only mark keys dirty (all of them for a coalesced
 * arrival, including raw ROMs hidden by Find or Starred); hm_art_apply()
 * advances the marked keys when no batch is outstanding, so the selected game
 * is then reloaded first and its current picture stays until the new one is
 * ready. */
static unsigned g_hm_art_epoch[BROWSER_MAX];
static unsigned char g_hm_art_dirty[BROWSER_MAX];
static int g_hm_art_any, g_hm_art_all;
static unsigned g_hm_load_serial, g_hm_load_dirty;
static int g_hm_load_rom = -1, g_hm_load_open = -1, g_hm_load_active;
/* The raw games of the batch in flight, in job order (hm_result_rom). */
static int g_hm_batch_rom[1 + ML_NEIGHBORS];
static unsigned g_hm_batch_n;
static unsigned g_hm_load_left;
static int g_hm_uploaded, g_hm_still_for = -1;
#define HM_UPLOAD_BUDGET_US 4000   /* picture uploads a frame (hm_load_service) */

static unsigned hm_epoch(int rom)
{
   return g_hm_epoch[rom] ? g_hm_epoch[rom] : 1;
}
static unsigned hm_art_epoch(int rom)
{
   return g_hm_art_epoch[rom] ? g_hm_art_epoch[rom] : 1;
}
/* 1 if an arrival marked this game's artwork and it has not been applied. */
static int hm_art_pending(int rom)
{
   return rom >= 0 && rom < BROWSER_MAX &&
          (g_hm_art_all || g_hm_art_dirty[rom]);
}
/* Advance every marked artwork key.  Only between batches (hm_load_pump),
 * never while a request is outstanding, so arrivals cannot starve it. */
static void hm_art_apply(void)
{
   if (!g_hm_art_any)
      return;
   for (int i = 0; i < BROWSER_MAX; i++)
      if (hm_art_pending(i))
      {
         unsigned next = hm_art_epoch(i) + 1;
         g_hm_art_epoch[i] = next ? next : 1;
         g_hm_art_dirty[i] = 0;
      }
   g_hm_art_any = g_hm_art_all = 0;
}
/* When to ask again.  A failure that may pass (I/O, memory) after 1 s, then
 * every 4 s; a missing picture after 30 s; content that can never decode
 * (a corrupt cover) after 10 minutes -- new artwork for the game makes it
 * due at once anyway (its art key changes). */
#define HM_RETRY_INVALID_US 600000000u
static uint64_t hm_retry(int status, unsigned *attempts)
{
   if (status == ML_ERROR)
      return plat_time_us() + ((*attempts)++ ? 4000000u : 1000000u);
   *attempts = 0;
   if (status == ML_INVALID)
      return plat_time_us() + HM_RETRY_INVALID_US;
   return status == ML_ABSENT ? plat_time_us() + 30000000u : 0;
}
static const hm_meta *hm_metadata(int rom)
{
   return rom >= 0 && rom < BROWSER_MAX && g_hm_meta[rom].status &&
          g_hm_meta[rom].epoch == hm_epoch(rom) ? &g_hm_meta[rom] : NULL;
}
static int home_cached_states(int rom)
{
   const hm_meta *m = hm_metadata(rom);
   int any = 0, unknown = !m;
   for (int i = 0; i < PSP_STATE_SLOT_COUNT; i++)
   {
      int state = m ? m->value.state[i] : ML_UNKNOWN;
      g_browser_state_exists[i] = state == ML_PRESENT || state == ML_OLD_ONLY;
      any |= g_browser_state_exists[i];
      unknown |= state == ML_UNKNOWN;
   }
   return any || unknown; /* An unfinished query must not hide the shelf. */
}
/* 1 when the game's save-state metadata is current and it has no state at
 * all: the shelf, opened before that was known, has nothing to offer. */
static int home_states_known_empty(int rom)
{
   const hm_meta *m = hm_metadata(rom);
   if (!m) return 0;
   for (int i = 0; i < PSP_STATE_SLOT_COUNT; i++)
      if (m->value.state[i] != ML_MISSING) return 0;
   return 1;
}
/* 1 when the game has a point to continue from (state_slots.h
 * psp_state_resume_path), as its metadata says. */
static int home_has_resume(int rom)
{
   const hm_meta *m = hm_metadata(rom);
   return m && m->value.resume == ML_PRESENT;
}
static void home_state_invalidate(int rom)
{
   if (rom < 0 || rom >= BROWSER_MAX) return;
   unsigned next = hm_epoch(rom) + 1;
   g_hm_epoch[rom] = next ? next : 1;
   g_hm_load_dirty = 1;
}

/* ---- pictures --------------------------------------------------------- */

/* A .shot (state_slots.h: 16-byte header, then rows of PSP-order 565 at a
 * stride of 256) into RGBA.  0 = read. */
static int hm_shot_read_inner(const char *path, uint32_t *rgba, unsigned *w,
                        unsigned *h)
{
   unsigned char hdr[PSP_STATE_THUMB_HEADER_SIZE];
   uint16_t row[PSP_STATE_SHOT_STRIDE];
   unsigned x, y;
   SceUID fd = sceIoOpen(path, PSP_O_RDONLY, 0);
   int ok;
   if (fd < 0)
      return -1;
   ok = sceIoRead(fd, hdr, sizeof(hdr)) == (int)sizeof(hdr) &&
        psp_state_shot_check(hdr, w, h) == 0;
   for (y = 0; ok && y < *h; y++)
   {
      ok = sceIoRead(fd, row, sizeof(row)) == (int)sizeof(row);
      for (x = 0; ok && x < *w; x++)
      {
         unsigned v = row[x];
         unsigned r = v & 31, g = (v >> 5) & 63, b = (v >> 11) & 31;
         rgba[y * *w + x] = 0xFF000000u | (((b << 3) | (b >> 2)) << 16) |
                            (((g << 2) | (g >> 4)) << 8) | ((r << 3) | (r >> 2));
      }
   }
   sceIoClose(fd);
   return ok ? 0 : -1;
}

static int hm_shot_read(const char *path, uint32_t *rgba, unsigned *w, unsigned *h)
{
   unsigned long long t = md_begin();
   int rc = hm_shot_read_inner(path, rgba, w, h);
   md_end(MD_ART_READ, t);
   return rc;
}

/* The scene file of a game: scenes/<stem>.shot in the data folder. */
static int hm_scene_path(int rom, char *out, size_t cap)
{
   extern char g_dir_base[];
   const char *base = g_roms[rom].base;
   int n = snprintf(out, cap, "%s/scenes/%.*s.shot", g_dir_base,
                    (int)ui_rom_stem_length(base), base);
   return n > 0 && (size_t)n < cap ? 0 : -1;
}

/* A title screen artfetch.h fetched: titles/<stem>.png, decoded into `rgba`
 * (PSP_STATE_SHOT_MAX_W x _H at most: a larger one is scaled down to fit,
 * nearest, keeping its shape) in the scene's layout.  For a game never
 * played -- no scene yet -- so its tile and the picture behind the row are
 * the game's own title screen rather than a plain card. */
static int hm_title_read(int rom, uint32_t *rgba, unsigned *ow, unsigned *oh)
{
   extern char g_dir_base[];
   const char *base = g_roms[rom].base;
   char path[PSP_FILE_PATH_CAP];
   unsigned char *file, *pix;
   unsigned long long t;
   int flen = 0, w = 0, h = 0, nc = 0, tw, th, x, y;
   if (snprintf(path, sizeof(path), "%s/titles/%.*s.png", g_dir_base,
                (int)ui_rom_stem_length(base), base) >= (int)sizeof(path))
      return -1;
   file = art_slurp(path, &flen);
   if (!file)
      return -1;
   t = md_begin();
   if (!stbi_info_from_memory(file, flen, &w, &h, &nc) || w <= 0 || h <= 0 ||
       w > 2048 || h > 2048)
   {
      free(file);
      md_end(MD_DECODE, t);
      return -1;
   }
   pix = stbi_load_from_memory(file, flen, &w, &h, &nc, 4);
   free(file);
   md_end(MD_DECODE, t);
   if (!pix)
      return -1;
   tw = w;
   th = h;
   if (tw > PSP_STATE_SHOT_MAX_W || th > PSP_STATE_SHOT_MAX_H)
   {
      if ((long)w * PSP_STATE_SHOT_MAX_H > (long)h * PSP_STATE_SHOT_MAX_W)
      {
         tw = PSP_STATE_SHOT_MAX_W;
         th = (int)((long)h * tw / w);
      }
      else
      {
         th = PSP_STATE_SHOT_MAX_H;
         tw = (int)((long)w * th / h);
      }
      if (tw < 1) tw = 1;
      if (th < 1) th = 1;
   }
   t = md_begin();
   for (y = 0; y < th; y++)
      for (x = 0; x < tw; x++)
      {
         const unsigned char *p = pix + 4 * ((size_t)(y * h / th) * w +
                                             (size_t)(x * w / tw));
         rgba[y * tw + x] = 0xFF000000u | ((uint32_t)p[2] << 16) |
                            ((uint32_t)p[1] << 8) | p[0];
      }
   md_end(MD_RESAMPLE, t);
   stbi_image_free(pix);
   *ow = (unsigned)tw;
   *oh = (unsigned)th;
   return 0;
}

/* Round the corners of a square RGBA picture, `r` px, by coverage. */
static void hm_round(uint32_t *px, int edge, int r)
{
   int x, y, c;
   for (c = 0; c < 4; c++)
      for (y = 0; y < r; y++)
         for (x = 0; x < r; x++)
         {
            int sx, sy, hits = 0;
            for (sy = 0; sy < 4; sy++)
               for (sx = 0; sx < 4; sx++)
               {
                  float dx = (float)r - ((float)x + ((float)sx + 0.5f) / 4.0f);
                  float dy = (float)r - ((float)y + ((float)sy + 0.5f) / 4.0f);
                  if (dx * dx + dy * dy <= (float)(r * r))
                     hits++;
               }
            {
               int px_x = (c & 1) ? edge - 1 - x : x;
               int px_y = (c & 2) ? edge - 1 - y : y;
               uint32_t *p = &px[px_y * edge + px_x];
               unsigned a = (*p >> 24) * (unsigned)hits / 16u;
               *p = (*p & 0x00FFFFFFu) | (a << 24);
            }
         }
}

/* Cover-fit a src picture (RGBA, sw x sh) into a square edge x edge:
 * the centre crop, nearest (pixel art stays pixel art) when it is being
 * enlarged, box-averaged when reduced. */
static void hm_square(const uint32_t *src, int sw, int sh, uint32_t *dst,
                      int edge)
{
   int s = sw < sh ? sw : sh, x0 = (sw - s) / 2, y0 = (sh - s) / 2, x, y;
   for (y = 0; y < edge; y++)
      for (x = 0; x < edge; x++)
      {
         if (s >= edge * 2)
         {
            /* reduce: average the source block */
            int ax = x0 + x * s / edge, bx = x0 + (x + 1) * s / edge;
            int ay = y0 + y * s / edge, by = y0 + (y + 1) * s / edge;
            unsigned r = 0, g = 0, b = 0, n = 0;
            int u, v;
            for (v = ay; v < by; v++)
               for (u = ax; u < bx; u++)
               {
                  uint32_t c = src[v * sw + u];
                  r += c & 0xFF; g += (c >> 8) & 0xFF; b += (c >> 16) & 0xFF;
                  n++;
               }
            if (!n) n = 1;
            dst[y * edge + x] = 0xFF000000u | ((b / n) << 16) |
                                ((g / n) << 8) | (r / n);
         }
         else
            dst[y * edge + x] = src[(y0 + y * s / edge) * sw + x0 +
                                    x * s / edge];
      }
}

/* PSP-order 565 (a UI texture) -> RGBA, w x h at `stride` texels. */
static void hm_from565(const uint16_t *src, int stride, int w, int h,
                       uint32_t *dst)
{
   int x, y;
   for (y = 0; y < h; y++)
      for (x = 0; x < w; x++)
      {
         unsigned v = src[y * stride + x];
         unsigned r = v & 31, g = (v >> 5) & 63, b = (v >> 11) & 31;
         dst[y * w + x] = 0xFF000000u | (((b << 3) | (b >> 2)) << 16) |
                          (((g << 2) | (g >> 4)) << 8) | ((r << 3) | (r >> 2));
      }
}

/* ---- tiles -------------------------------------------------------------- */

typedef struct
{
   int rom;            /* g_roms index, -1 = free                          */
   int state;          /* 0 = not looked at, 1 = picture, -1 = none        */
   vs_img *img;
   float x, s;         /* where it is drawn now (eased), native px         */
   int seen;           /* the frame it was last drawn                      */
   unsigned epoch, attempts;
   uint64_t retry_us;
   unsigned art_epoch; /* hm_art_epoch when the picture was made           */
   unsigned char blank, wanted; /* cartridge tiles: menu_load_result        */
   vs_img *halo;       /* its outline blurred (hm_halo_make), or NULL      */
   uint32_t tone;      /* the picture's colour, for the glow               */
} hm_tile;
/* whether the tiles held were made as cartridges */
static int g_hm_carts_made = -1;

static hm_tile g_hm_tile[HM_TILES];
static vs_img *g_hm_tile_pool[HM_TILES];
static int g_hm_tile_pool_n;
static unsigned g_hm_frame;
static uint32_t *g_hm_buf;          /* 240 x 160 RGBA scratch              */
static uint32_t *g_hm_sq;           /* HM_TEX^2 RGBA scratch               */

static void hm_tile_pool_put(vs_img *im)
{
   if (!im)
      return;
   if (g_hm_tile_pool_n < HM_TILES)
      g_hm_tile_pool[g_hm_tile_pool_n++] = im;
   else
      vs_img_free(im);
}

static vs_img *hm_tile_pool_take(void)
{
   int i;
   for (i = g_hm_tile_pool_n - 1; i >= 0; i--)
      if (vs_img_writable(g_hm_tile_pool[i]))
      {
         vs_img *im = g_hm_tile_pool[i];
         g_hm_tile_pool[i] = g_hm_tile_pool[--g_hm_tile_pool_n];
         return im;
      }
   return NULL;
}

static void hm_tile_pool_clear(void)
{
   int i;
   for (i = 0; i < g_hm_tile_pool_n; i++)
      vs_img_free(g_hm_tile_pool[i]);
   g_hm_tile_pool_n = 0;
}

static hm_tile *hm_tile_peek(int rom)
{
   int i;
   for (i = 0; i < HM_TILES; i++)
      if (g_hm_tile[i].rom == rom)
         return &g_hm_tile[i];
   return NULL;
}

static int hm_scratch(void)
{
   if (!g_hm_buf)
      g_hm_buf = (uint32_t *)malloc(PSP_STATE_SHOT_MAX_W *
                                    PSP_STATE_SHOT_MAX_H * 4);
   if (!g_hm_sq)
      g_hm_sq = (uint32_t *)malloc(HM_TEX * HM_TEX * 4);
   return g_hm_buf && g_hm_sq ? 0 : -1;
}

/* ---- the selected game's halo ------------------------------------------- */

/* A tile's outline, blurred: HM_HALO_N texels, the tile in the middle with
 * HM_HALO_P around it.  White with the coverage as alpha, so one picture is
 * the soft shadow (tinted black) and the glow (tinted with the tile's own
 * colour), and it follows a cartridge's outline as it does a square cover. */
#define HM_HALO_N 64
#define HM_HALO_P 12

static vs_img *g_hm_halo_card;      /* a card with no picture: a rounded box */

static void hm_halo_blur(unsigned char *a)
{
   static unsigned char b[HM_HALO_N * HM_HALO_N];
   int pass, x, y, k;
   for (pass = 0; pass < 6; pass++)
   {
      /* rows, then columns, in turn: three passes of each */
      int step = pass & 1 ? HM_HALO_N : 1, line = pass & 1 ? 1 : HM_HALO_N;
      memcpy(b, a, sizeof(b));
      for (y = 0; y < HM_HALO_N; y++)
         for (x = 0; x < HM_HALO_N; x++)
         {
            unsigned sum = 0;
            for (k = -3; k <= 3; k++)
               if (x + k >= 0 && x + k < HM_HALO_N)
                  sum += b[y * line + (x + k) * step];
            a[y * line + x * step] = (unsigned char)(sum / 7);
         }
   }
}

static vs_img *hm_halo_img(unsigned char *a, vs_img *im)
{
   static uint32_t px[HM_HALO_N * HM_HALO_N];
   int i;
   hm_halo_blur(a);
   for (i = 0; i < HM_HALO_N * HM_HALO_N; i++)
      px[i] = 0x00FFFFFFu | ((uint32_t)a[i] << 24);
   if (!im)
      im = vs_img_new(HM_HALO_N, HM_HALO_N);
   if (im)
      vs_img_set(im, px, HM_HALO_N);
   return im;
}

/* From a tile's pixels (RGBA, w x h). */
static void hm_halo_make(hm_tile *t, const uint32_t *pix, int w, int h)
{
   static unsigned char a[HM_HALO_N * HM_HALO_N];
   const int in = HM_HALO_N - 2 * HM_HALO_P;
   uint64_t sr = 0, sg = 0, sb = 0, sw = 0;
   int x, y;
   if (w < in || h < in)
      return;
   memset(a, 0, sizeof(a));
   for (y = 0; y < in; y++)
      for (x = 0; x < in; x++)
      {
         uint32_t c = pix[(y * h / in + h / (2 * in)) * w +
                          x * w / in + w / (2 * in)];
         unsigned r = c & 255, g = (c >> 8) & 255, b = (c >> 16) & 255;
         unsigned al = c >> 24, hi, lo, weight;
         hi = r > g ? (r > b ? r : b) : (g > b ? g : b);
         lo = r < g ? (r < b ? r : b) : (g < b ? g : b);
         a[(y + HM_HALO_P) * HM_HALO_N + x + HM_HALO_P] = (unsigned char)al;
         /* coloured texels count for more than black, white and grey */
         weight = al > 128 ? 8 + (hi - lo) : 0;
         sr += (uint64_t)r * weight; sg += (uint64_t)g * weight;
         sb += (uint64_t)b * weight; sw += weight;
      }
   if (sw)
   {
      unsigned r = (unsigned)(sr / sw), g = (unsigned)(sg / sw),
               b = (unsigned)(sb / sw);
      unsigned hi = r > g ? (r > b ? r : b) : (g > b ? g : b);
      if (hi < 1) hi = 1;
      /* as bright as it goes, its hue kept */
      r = r * 255 / hi; g = g * 255 / hi; b = b * 255 / hi;
      t->tone = (b << 16) | (g << 8) | r;
   }
   else
      t->tone = 0x00FFFFFFu;
   if (t->halo && !vs_img_writable(t->halo))
   {
      vs_img_free(t->halo);
      t->halo = NULL;
   }
   t->halo = hm_halo_img(a, t->halo);
}

static vs_img *hm_halo_card(void)
{
   static unsigned char a[HM_HALO_N * HM_HALO_N];
   const int in = HM_HALO_N - 2 * HM_HALO_P;
   int x, y;
   if (g_hm_halo_card)
      return g_hm_halo_card;
   memset(a, 0, sizeof(a));
   for (y = 0; y < in; y++)
      for (x = 0; x < in; x++)
         a[(y + HM_HALO_P) * HM_HALO_N + x + HM_HALO_P] = 255;
   g_hm_halo_card = hm_halo_img(a, NULL);
   return g_hm_halo_card;
}

static void hm_tile_drop(hm_tile *t)
{
   if (t->img)
      vs_img_free(t->img);
   if (t->halo)
      vs_img_free(t->halo);
   memset(t, 0, sizeof(*t));
   t->rom = -1;
}

/* The selected game's mark, drawn under its tile (the frame: over it). */
static void hm_select_under(const hm_tile *t, float x, float y, float fade)
{
   vs_img *halo = t->state == 1 && t->img && t->halo ? t->halo : NULL;
   float k = t->s / (float)(HM_HALO_N - 2 * HM_HALO_P);
   float m = HM_HALO_P * k, d = HM_HALO_N * k;
   uint32_t a = (uint32_t)fade;
   if (g_pcfg.ui_select == PCFG_SELECT_FRAME)
   {
      /* (the glow would fill the see-through corners of a cartridge) */
      if (!g_pcfg.ui_carts)
         vs_shadow(x - 6, y - 6, t->s + 12, t->s + 12, 22, 16,
                   VS_HEX(0xFFFFFF, 54));
      return;
   }
   if (g_pcfg.ui_select == PCFG_SELECT_OFF)
      return;
   if (!halo)
      halo = hm_halo_card();
   if (!halo)
      return;
   if (g_pcfg.ui_select == PCFG_SELECT_SHADOW)
   {
      /* lifted off the page: the shadow falls down and a little wide */
      vs_img_draw(halo, x - m, y - m + 16, d, d, VS_HEX(0x000000, a), 1);
      vs_img_draw(halo, x - m, y - m + 8, d, d,
                  VS_HEX(0x000000, (a * 190) / 255), 1);
   }
   else
   {
      uint32_t tone = (t->state == 1 && t->halo ? t->tone
                       : 0x00FFFFFFu) & 0x00FFFFFFu;
      float g = d * 0.07f;
      vs_img_draw(halo, x - m - g, y - m - g, d + 2 * g, d + 2 * g,
                  tone | (a << 24), 1);
      vs_img_draw(halo, x - m, y - m, d, d, tone | (a << 24), 1);
   }
}

static hm_tile *hm_tile_find(int rom)
{
   int i, oldest = 0;
   for (i = 0; i < HM_TILES; i++)
      if (g_hm_tile[i].rom == rom)
         return &g_hm_tile[i];
   for (i = 0; i < HM_TILES; i++)
   {
      if (g_hm_tile[i].rom < 0)
      {
         oldest = i;
         break;
      }
      if (g_hm_tile[i].seen < g_hm_tile[oldest].seen)
         oldest = i;
   }
   if (g_hm_tile[oldest].img)
      hm_tile_pool_put(g_hm_tile[oldest].img);
   if (g_hm_tile[oldest].halo)
      vs_img_free(g_hm_tile[oldest].halo);
   memset(&g_hm_tile[oldest], 0, sizeof(g_hm_tile[oldest]));
   g_hm_tile[oldest].rom = rom;
   g_hm_tile[oldest].x = -1.0f;
   return &g_hm_tile[oldest];
}

/* The tile from its thumbnail (art_thumb_load: a small copy made when the
 * cover arrived).  One read and a centre crop, no decode.  1 = t has its
 * picture; 0 = no thumbnail, and hm_tile_load makes the tile the slow way. */
static int hm_thumb_tile(hm_tile *t)
{
   uint16_t *th;
   uint32_t *big;
   int tw = ART_THUMB_W, tht = ART_THUMB_H;
   if (hm_scratch() != 0)
      return 0;
   th = (uint16_t *)malloc((size_t)ART_THUMB_W * ART_THUMB_H * 2);
   if (!th)
      return 0;
   if (art_thumb_load(t->rom, th, ART_THUMB_W, &tw, &tht) != 0)
   {
      free(th);
      return 0;
   }
   big = (uint32_t *)malloc((size_t)tw * tht * 4);
   if (!big)
   {
      free(th);
      return 0;
   }
   hm_from565(th, ART_THUMB_W, tw, tht, big);
   free(th);
   hm_square(big, tw, tht, g_hm_sq, HM_TEX);
   free(big);
   hm_round(g_hm_sq, HM_TEX, 29);
   t->img = vs_img_new(HM_TEX, HM_TEX);
   if (!t->img)
      return 0;
   vs_img_set(t->img, g_hm_sq, HM_TEX);
   t->state = 1;
   return 1;
}

/* Make the tile's picture: box art, else the scene.  One per frame. */
static void hm_tile_load(const char *rom_dir, hm_tile *t)
{
   char path[PSP_FILE_PATH_CAP];
   unsigned w = 0, h = 0;
   art_slot a;
   const uint16_t *art;
   t->state = -1;
   if (hm_scratch() != 0)
      return;
   a.aw = ART_PX_W; a.ah = ART_PX_H;
   art = art_get(rom_dir, t->rom, 1, &a);
   if (art && a.aw > 0 && a.ah > 0 && a.aw <= ART_TEX_W && a.ah <= ART_TEX_H)
   {
      uint32_t *big = (uint32_t *)malloc((size_t)a.aw * a.ah * 4);
      if (big)
      {
         hm_from565(art, ART_TEX_W, a.aw, a.ah, big);
         hm_square(big, a.aw, a.ah, g_hm_sq, HM_TEX);
         free(big);
         t->state = 1;
      }
   }
   else if ((hm_scene_path(t->rom, path, sizeof(path)) == 0 &&
             hm_shot_read(path, g_hm_buf, &w, &h) == 0) ||
            hm_title_read(t->rom, g_hm_buf, &w, &h) == 0)
   {
      hm_square(g_hm_buf, (int)w, (int)h, g_hm_sq, HM_TEX);
      t->state = 1;
   }
   if (t->state == 1)
   {
      hm_round(g_hm_sq, HM_TEX, 29);
      t->img = vs_img_new(HM_TEX, HM_TEX);
      if (t->img)
         vs_img_set(t->img, g_hm_sq, HM_TEX);
      else
         t->state = -1;
   }
}

/* A game with no picture: a card in its console's colour, a cartridge and
 * its name. */
static void hm_card(float x, float y, float s, int rom, uint32_t a)
{
   char name[64];
   int con = g_pcfg.console;
   vs_rrect_grad_v(x, y, s, s, s * 0.125f, VS_ALPHA(hm_deep(con, 0), a),
                   VS_ALPHA(hm_deep(con, 1), a));
   vs_icon(VS_I_CART, x + s * 0.5f, y + s * 0.37f, s * 0.36f,
           VS_HEX(0xFFFFFF, (a * 200) / 255));
   rom_display_name(&g_roms[rom], name, sizeof(name), 1);
   vs_text_fit(VS_CAPTION, name, s - (s >= 110 ? 20 : 12));
   vs_text_c(VS_CAPTION, x + s * 0.5f, y + s * 0.65f, name,
             VS_HEX(0xFFFFFF, (a * 230) / 255));
}

/* The name on a shell that has no picture: one line, or two where the
 * label is tall enough. */
static void hm_cart_name(float x, float y, float s, int rom, uint32_t a)
{
   const cart_shell *c = cartart_shell(g_pcfg.console);
   char name[64], first[64];
   float k = s / CART_EDGE, room, cx, cy;
   uint32_t col;
   int cut = 0, i;
   if (!c)
      return;
   room = c->disc ? c->w * k * 0.6f : c->w * k - 8;
   cx = x + (c->x + c->w * 0.5f) * k;
   cy = y + (c->y + c->h * (c->disc ? 0.75f : 0.5f)) * k;
   col = VS_HEX(c->disc ? 0x14161F : 0xFFFFFF, (a * 235) / 255);
   rom_display_name(&g_roms[rom], name, sizeof(name), 1);
   if (!c->disc && c->h * k >= 40 && vs_text_w(VS_CAPTION, name) > room)
      /* the last space the first line still fits at */
      for (i = 1; name[i]; i++)
         if (name[i] == ' ')
         {
            snprintf(first, sizeof(first), "%.*s", i, name);
            if (vs_text_w(VS_CAPTION, first) <= room)
               cut = i;
         }
   if (cut)
   {
      snprintf(first, sizeof(first), "%.*s", cut, name);
      vs_text_c(VS_CAPTION, cx, cy - 20, first, col);
      memmove(name, name + cut + 1, strlen(name + cut + 1) + 1);
      cy += 9;
   }
   vs_text_fit(VS_CAPTION, name, room);
   vs_text_c(VS_CAPTION, cx, cy - 11, name, col);
}

/* ---- the focused game's picture ---------------------------------------- */

static struct
{
   int rom;            /* whose picture is loaded, -1 none                  */
   int state;          /* 1 = scene in img, 2 = hero art (g_hero), -1 none  */
   vs_img *img;
   int w, h;
   float a;            /* fade, 0..255                                      */
   /* the one before, fading out */
   vs_img *old;
   int old_w, old_h;
   float old_a;
   int old_rom;
   int old_state;
   unsigned epoch, attempts;
   uint64_t retry_us;
   unsigned art_epoch;
} g_hm_pic = { -1, 0, NULL, 0, 0, 0.0f, NULL, 0, 0, 0.0f, -1 };

/* A few dozen texels of the focused game's picture, smoothed: drawn over the
 * whole screen it is the picture out of focus (the backgrounds of
 * hm_backdrop). */
#define HM_BLUR_W 48
#define HM_BLUR_H 28
static vs_img *g_hm_blur;
static int g_hm_blur_rom = -1;

static void hm_blur_make(int rom, const void *pix, int w, int h, int is565)
{
   static uint32_t a[HM_BLUR_W * HM_BLUR_H], b[HM_BLUR_W * HM_BLUR_H];
   int x, y, i, j, pass;
   if (w < 1 || h < 1)
      return;
   for (y = 0; y < HM_BLUR_H; y++)
      for (x = 0; x < HM_BLUR_W; x++)
      {
         unsigned r = 0, g = 0, bl = 0;
         for (j = 0; j < 4; j++)
            for (i = 0; i < 4; i++)
            {
               size_t at = (size_t)((y * 4 + j) * h / (HM_BLUR_H * 4)) * w +
                           (x * 4 + i) * w / (HM_BLUR_W * 4);
               if (is565)
               {
                  unsigned v = ((const uint16_t *)pix)[at];
                  r += (v >> 11) << 3;
                  g += ((v >> 5) & 63) << 2;
                  bl += (v & 31) << 3;
               }
               else
               {
                  uint32_t v = ((const uint32_t *)pix)[at];
                  r += v & 255;
                  g += (v >> 8) & 255;
                  bl += (v >> 16) & 255;
               }
            }
         a[y * HM_BLUR_W + x] = 0xFF000000u | (bl / 16) << 16 | (g / 16) << 8 |
                                r / 16;
      }
   for (pass = 0; pass < 2; pass++)
   {
      for (y = 0; y < HM_BLUR_H; y++)
         for (x = 0; x < HM_BLUR_W; x++)
         {
            unsigned r = 0, g = 0, bl = 0;
            for (j = -1; j <= 1; j++)
               for (i = -1; i <= 1; i++)
               {
                  int xx = x + i < 0 ? 0 : x + i >= HM_BLUR_W ? HM_BLUR_W - 1 : x + i;
                  int yy = y + j < 0 ? 0 : y + j >= HM_BLUR_H ? HM_BLUR_H - 1 : y + j;
                  uint32_t v = a[yy * HM_BLUR_W + xx];
                  r += v & 255;
                  g += (v >> 8) & 255;
                  bl += (v >> 16) & 255;
               }
            b[y * HM_BLUR_W + x] = 0xFF000000u | (bl / 9) << 16 |
                                   (g / 9) << 8 | r / 9;
         }
      memcpy(a, b, sizeof(a));
   }
   if (g_hm_blur)
      vs_img_free(g_hm_blur);
   g_hm_blur = vs_img_new(HM_BLUR_W, HM_BLUR_H);
   g_hm_blur_rom = g_hm_blur ? rom : -1;
   if (g_hm_blur)
      vs_img_set(g_hm_blur, a, HM_BLUR_W);
}

/* 1-slot reusable still texture spare: avoids CDRAM sceKernelAllocMemBlock,
 * sceGxmMapMemory, and 2.1 MiB uncached memset on steady-state game switches
 * without raising peak CDRAM usage above two stills. */
static vs_img *g_hm_still_spare;
static int g_hm_still_spare_w, g_hm_still_spare_h;

static void hm_still_spare_drop(void)
{
   if (g_hm_still_spare)
      vs_img_free(g_hm_still_spare);
   g_hm_still_spare = NULL;
   g_hm_still_spare_w = g_hm_still_spare_h = 0;
}

static void hm_still_spare_put(vs_img *im, int w, int h)
{
   if (!im)
      return;
   if (g_hm_still_spare)
      vs_img_free(g_hm_still_spare);
   g_hm_still_spare = im;
   g_hm_still_spare_w = w;
   g_hm_still_spare_h = h;
}

static vs_img *hm_still_spare_take(int w, int h)
{
   if (g_hm_still_spare && g_hm_still_spare_w == w &&
       g_hm_still_spare_h == h && vs_img_writable(g_hm_still_spare))
   {
      vs_img *im = g_hm_still_spare;
      g_hm_still_spare = NULL;
      g_hm_still_spare_w = g_hm_still_spare_h = 0;
      return im;
   }
   return NULL;
}

static void hm_pic_load_decode(int rom)
{
   char path[PSP_FILE_PATH_CAP];
   unsigned w = 0, h = 0;
   /* the picture on screen now becomes the one fading out */
   if (g_hm_pic.old)
      vs_img_free(g_hm_pic.old);
   g_hm_pic.old = g_hm_pic.state == 1 ? g_hm_pic.img : NULL;
   g_hm_pic.old_w = g_hm_pic.w;
   g_hm_pic.old_h = g_hm_pic.h;
   g_hm_pic.old_a = g_hm_pic.state == 1 ? g_hm_pic.a : 0.0f;
   g_hm_pic.old_rom = g_hm_pic.rom;
   if (g_hm_pic.state != 1 && g_hm_pic.img)
      vs_img_free(g_hm_pic.img);
   g_hm_pic.img = NULL;
   g_hm_pic.rom = rom;
   g_hm_pic.state = -1;
   g_hm_pic.a = 0.0f;
   unsigned long long hero_t = md_begin();
   const uint16_t *hero = hero_get(rom, 1);
   md_end(MD_HERO, hero_t);
   if (hero && g_hero_precomposed)
   {
      g_hm_pic.state = 2;         /* drawn from the browser's own hero */
      return;
   }
   if (hm_scratch() == 0 &&
       ((hm_scene_path(rom, path, sizeof(path)) == 0 &&
         hm_shot_read(path, g_hm_buf, &w, &h) == 0) ||
        hm_title_read(rom, g_hm_buf, &w, &h) == 0))
   {
      g_hm_pic.img = vs_img_new((int)w, (int)h);
      if (g_hm_pic.img)
      {
         vs_img_set(g_hm_pic.img, g_hm_buf, (int)w);
         g_hm_pic.w = (int)w;
         g_hm_pic.h = (int)h;
         g_hm_pic.state = 1;
         hm_blur_make(rom, g_hm_buf, (int)w, (int)h, 0);
      }
   }
}

static void hm_pic_load(int rom)
{
   unsigned started = sceKernelGetSystemTimeLow();
   unsigned long long t = md_begin();
   if (md_active()) fe_evt("home_still_begin rom=%d", rom);
   hm_pic_load_decode(rom);
   md_end(MD_STILL, t);
   fe_evt("home_still rom=%d load_us=%u state=%d", rom,
          (unsigned)(sceKernelGetSystemTimeLow() - started), g_hm_pic.state);
}

/* ---- the preview: the last ten seconds played -------------------------- */

#include "preview_vita.h"

#define HM_CLIP_WAIT   48       /* frames resting on a game after it is
                                 * selected (IDLE_SELECTED) before its clip
                                 * starts: about a second in all            */
#define HM_CLIP_REST   2500000u /* us of the still between two plays        */
#define HM_CLIP_TEX    3        /* textures in turn: the GPU may still be
                                 * drawing the one before last              */

enum { HC_OFF = 0, HC_PLAY, HC_OUT, HC_REST };

static struct
{
   int rom;                 /* whose clip is open, -1 none                  */
   int none_for;            /* a game known to have none (this visit)       */
   vs_img *tex[HM_CLIP_TEX];
   unsigned w, h;
   int shown;               /* the texture on screen, -1 none yet           */
   int phase;
   float a;                 /* fade, 0..255                                 */
   clip_preview_frame next;
   int have_next;
   unsigned acc_us;         /* time since the frame on screen came          */
   unsigned last_us;
   unsigned rest_us;
   unsigned us_per_tick;
   uint32_t token;
   int ended;
   int vid;                 /* the preview is a scraped video, not a clip   */
} g_hm_clip = { .rom = -1, .none_for = -1, .shown = -1 };

static uint32_t g_hm_clip_serial;
static int g_hm_clip_selection = -1;
static int g_hm_clip_disabled;

/* video: videos/<game>.mp4 (what ScreenScraper brought); else the clip of
 * the last play.  The worker finds out whether the file is there. */
static int hm_clip_path(int rom, char *out, size_t cap, int video)
{
   extern char g_dir_base[];
   const char *base = g_roms[rom].base;
   int n = snprintf(out, cap, video ? "%s/videos/%.*s.mp4" : "%s/clips/%.*s.clip",
                    g_dir_base, (int)ui_rom_stem_length(base), base);
   return n > 0 && (size_t)n < cap ? 0 : -1;
}

static void hm_clip_cancel(void)
{
   if (g_hm_clip.have_next)
      clip_preview_release(g_hm_clip.next.slot);
   g_hm_clip.have_next = 0;
   g_hm_clip.token = ++g_hm_clip_serial;
   clip_preview_cancel(g_hm_clip.token);
   g_hm_clip.rom = -1;
   g_hm_clip.shown = -1;
   g_hm_clip.phase = HC_OFF;
   g_hm_clip.a = 0.0f;
   g_hm_clip.ended = 0;
   g_hm_clip.acc_us = 0;
   g_hm_clip.rest_us = 0;
   g_hm_clip.us_per_tick = 0;
}

static void hm_clip_drop(void)
{
   int i;
   hm_clip_cancel();
   for (i = 0; i < HM_CLIP_TEX; i++)
   {
      if (g_hm_clip.tex[i])
         vs_img_free(g_hm_clip.tex[i]);
      g_hm_clip.tex[i] = NULL;
   }
   g_hm_clip.w = g_hm_clip.h = 0;
   g_hm_clip.none_for = -1;
   g_hm_clip_selection = -1;
}

/* Selection invalidation happens before hero/scene loading can block. */
static void hm_selection_tick(int rom)
{
   if (g_hm_clip_selection == rom)
      return;
   g_hm_clip_selection = rom;
   hm_clip_cancel();
   g_hm_clip.none_for = -1;
   if (g_hm_pic.old)
      hm_still_spare_put(g_hm_pic.old, g_hm_pic.old_w, g_hm_pic.old_h);
   g_hm_pic.old = NULL;
   g_hm_pic.old_a = 0.0f;
   g_hm_pic.old_rom = -1;
   if (g_pcfg.previews)
      (void)clip_preview_start();
}

static void hm_clip_open2(int rom, int video)
{
   char path[PSP_FILE_PATH_CAP];
   hm_clip_cancel();
   if (hm_clip_path(rom, path, sizeof(path), video) != 0 ||
       clip_preview_request(g_hm_clip.token, path) != 0)
   {
      g_hm_clip.none_for = rom;
      return;
   }
   g_hm_clip.rom = rom;
   g_hm_clip.vid = video;
   g_hm_clip.phase = HC_PLAY;
   g_hm_clip.acc_us = 0;
   g_hm_clip.last_us = sceKernelGetSystemTimeLow();
   fe_evt("home_clip_request rom=%d token=%u path=%s", rom, g_hm_clip.token, path);
}

static void hm_clip_open(int rom)
{
   hm_clip_open2(rom, 0);        /* the last play's clip first, then the scraped video */
}

static int hm_clip_textures(unsigned w, unsigned h)
{
   int i;
   if (g_hm_clip.w == w && g_hm_clip.h == h)
      return 0;
   for (i = 0; i < HM_CLIP_TEX; i++)
   {
      if (g_hm_clip.tex[i])
         vs_img_free(g_hm_clip.tex[i]);
      g_hm_clip.tex[i] = NULL;
   }
   g_hm_clip.w = w;
   g_hm_clip.h = h;
   g_hm_clip.shown = -1;
   return 0;
}

/* Main thread only times, fades and publishes one immutable CPU frame. */
static void hm_clip_tick(int rom, int idle)
{
   unsigned now, dt, us;
   if (!g_pcfg.previews)
   {
      if (!g_hm_clip_disabled)
         hm_clip_cancel();
      g_hm_clip_disabled = 1;
      return;
   }
   g_hm_clip_disabled = 0;
   if (g_hm_clip.rom != rom)
   {
      /* another game: the one before stops at once (its picture is
       * already fading out with the still) */
      if (g_hm_clip.rom >= 0)
         hm_clip_cancel();
      if (idle >= IDLE_SELECTED + HM_CLIP_WAIT && g_hm_clip.none_for != rom)
         hm_clip_open(rom);
      if (g_hm_clip.rom < 0)
         return;
   }
   if (idle < IDLE_SELECTED)
   {
      g_hm_clip.last_us = sceKernelGetSystemTimeLow();
      return;                   /* retain the frame, not background disk reads */
   }
   now = sceKernelGetSystemTimeLow();
   dt = now - g_hm_clip.last_us;
   g_hm_clip.last_us = now;
   if (dt > 100000)
      dt = 100000;              /* a stall is not a reason to skip ahead */
   us = g_hm_clip.us_per_tick ? g_hm_clip.us_per_tick : 16743u;

   switch (g_hm_clip.phase)
   {
   case HC_PLAY:
      if (!g_hm_clip.have_next && !g_hm_clip.ended)
         g_hm_clip.have_next = clip_preview_take(g_hm_clip.token, &g_hm_clip.next);
      if (g_hm_clip.have_next && g_hm_clip.next.ended)
      {
         int bad = g_hm_clip.next.bad;
         clip_preview_release(g_hm_clip.next.slot);
         g_hm_clip.have_next = 0;
         g_hm_clip.ended = 1;
         if (bad && !g_hm_clip.vid && g_hm_clip.shown < 0)
         {
            /* no clip of the last play: the scraped video, if there is one */
            hm_clip_open2(rom, 1);
            return;
         }
         if (bad)
         {
            hm_clip_cancel();
            g_hm_clip.none_for = rom;
            return;
         }
      }
      g_hm_clip.acc_us += dt;
      if (g_hm_clip.have_next &&
          (g_hm_clip.shown < 0 ||
           g_hm_clip.acc_us >= g_hm_clip.next.ticks * us))
      {
         int t = -1;
         if (g_hm_clip.next.token != g_hm_clip.token ||
             hm_clip_textures(g_hm_clip.next.w, g_hm_clip.next.h) != 0)
         {
            hm_clip_cancel();
            g_hm_clip.none_for = rom;
            return;
         }
         if (g_hm_uploaded) break;
         for (int step = 1; step <= HM_CLIP_TEX; step++)
         {
            int at = (g_hm_clip.shown + step) % HM_CLIP_TEX;
            if (at != g_hm_clip.shown && g_hm_clip.tex[at] &&
                vs_img_writable(g_hm_clip.tex[at]))
            { t = at; break; }
         }
         if (t < 0)
         {
            /* Lazily allocate one clip texture per frame instead of 3 at once. */
            for (int step = 1; step <= HM_CLIP_TEX; step++)
            {
               int at = (g_hm_clip.shown + step) % HM_CLIP_TEX;
               if (at != g_hm_clip.shown && !g_hm_clip.tex[at])
               {
                  g_hm_clip.tex[at] = vs_img_new_565((int)g_hm_clip.w,
                                                     (int)g_hm_clip.h);
                  if (!g_hm_clip.tex[at])
                  {
                     hm_clip_cancel();
                     g_hm_clip.none_for = rom;
                     return;
                  }
                  t = at;
                  break;
               }
            }
         }
         if (t < 0) break; /* Keep the CPU pin and old frame; never wait. */
         vs_img_set_565(g_hm_clip.tex[t], g_hm_clip.next.pixels,
                        (int)g_hm_clip.next.w);
         g_hm_uploaded = 1;
         if (g_hm_clip.shown < 0 && g_hm_blur_rom != rom)
            hm_blur_make(rom, g_hm_clip.next.pixels, (int)g_hm_clip.next.w,
                         (int)g_hm_clip.next.h, 1);
         g_hm_clip.us_per_tick = g_hm_clip.next.us_per_tick;
         if (g_hm_clip.shown < 0)
            fe_evt("home_clip open rom=%d token=%u frames=%u w=%u h=%u", rom,
                   g_hm_clip.token, g_hm_clip.next.frames, g_hm_clip.w, g_hm_clip.h);
         if (g_hm_clip.shown < 0 || g_hm_clip.acc_us > 4 * 2 * us)
            g_hm_clip.acc_us = 0;     /* the first frame, or a late one */
         else
            g_hm_clip.acc_us -= g_hm_clip.next.ticks * us;
         g_hm_clip.shown = t;
         clip_preview_release(g_hm_clip.next.slot);
         g_hm_clip.have_next = 0;
      }
      else if (!g_hm_clip.have_next && g_hm_clip.acc_us > 4 * 2 * us)
         g_hm_clip.acc_us = 4 * 2 * us;  /* still being read in */
      if (g_hm_clip.shown >= 0)
         hm_ease(&g_hm_clip.a, 255.0f, 0.12f);
      if (g_hm_clip.ended && !g_hm_clip.have_next)
      {
         if (g_hm_clip.shown < 0)
         {
            /* broken from the first frame */
            hm_clip_cancel();
            g_hm_clip.none_for = rom;
            return;
         }
         g_hm_clip.phase = HC_OUT;
      }
      break;
   case HC_OUT:
      /* the last frame, which is the still behind it, gives way to it */
      if (!hm_ease(&g_hm_clip.a, 0.0f, 0.12f))
      {
         g_hm_clip.phase = HC_REST;
         g_hm_clip.rest_us = 0;
      }
      break;
   case HC_REST:
      g_hm_clip.rest_us += dt;
      if (g_hm_clip.rest_us >= HM_CLIP_REST)
      {
         if (clip_preview_restart(g_hm_clip.token) != 0)
         {
            hm_clip_cancel();
            g_hm_clip.none_for = rom;
            return;
         }
         g_hm_clip.ended = 0;
         g_hm_clip.have_next = 0;
         g_hm_clip.shown = -1;
         g_hm_clip.acc_us = 0;
         g_hm_clip.phase = HC_PLAY;
      }
      break;
   default:
      break;
   }
}

/* A scene behind the page: four times its size (the 3x picture's own
 * crispness, a little larger), against the right edge, then veiled where
 * the text sits. */
/* The picture the whole screen high against the right edge; its left side
 * comes in gradually, so there is no cut line. */
static void hm_edge_draw(vs_img *im, int w, int h, float a, int linear)
{
   float dw = floorf((float)w * VS_H / (float)h + 0.5f), x = VS_W - dw;
   float fade = dw / 3.0f < 260.0f ? floorf(dw / 3.0f) : 260.0f;
   int i, n = 26;
   if (x <= 0)
   {
      /* wider than the screen: its middle is what is cut, on the left */
      vs_img_draw(im, x, 0, dw, VS_H, VS_HEX(0xFFFFFF, (int)a), linear);
      return;
   }
   for (i = 0; i < n; i++)
   {
      float l = floorf(x + fade * i / n), r = floorf(x + fade * (i + 1) / n);
      float t = (i + 0.5f) / n, k = t * t * (3.0f - 2.0f * t);
      vs_img_draw_src(im, (l - x) * w / dw, 0, (r - l) * w / dw, (float)h,
                      l, 0, r - l, VS_H, VS_HEX(0xFFFFFF, (int)(a * k)),
                      linear);
   }
   {
      float l = floorf(x + fade);
      vs_img_draw_src(im, (l - x) * w / dw, 0, (VS_W - l) * w / dw, (float)h,
                      l, 0, VS_W - l, VS_H, VS_HEX(0xFFFFFF, (int)a), linear);
   }
}

/* The picture over the whole screen: as large as it takes, the rest cut. */
static void hm_cover_draw(vs_img *im, int w, int h, float a, int linear)
{
   float kx = (float)VS_W / w, ky = (float)VS_H / h, k = kx > ky ? kx : ky;
   float dw = w * k, dh = h * k;
   vs_img_draw(im, (VS_W - dw) * 0.5f, (VS_H - dh) * 0.5f, dw, dh,
               VS_HEX(0xFFFFFF, (int)a), linear);
}

static void hm_scene_draw(vs_img *im, int w, int h, float a, int linear)
{
   if (!im || a <= 0.5f || w < 1 || h < 1)
      return;
   if (g_pcfg.ui_homebg == PCFG_HOMEBG_FULL)
      hm_cover_draw(im, w, h, a, linear);
   else if (g_pcfg.ui_homebg == PCFG_HOMEBG_EDGE)
      hm_edge_draw(im, w, h, a, linear);
}

static void hm_backdrop(int rom, float dy)
{
   int con = g_pcfg.console, mode = g_pcfg.ui_homebg;
   int clip = g_hm_clip.rom == rom && g_hm_clip.shown >= 0;
   int still = g_hm_pic.rom == rom && g_hm_pic.state == 1;
   int has = mode != PCFG_HOMEBG_OFF &&
             ((g_hm_pic.rom == rom && g_hm_pic.state > 0) || clip);
   vs_rect(0, 0, VS_W, VS_H, HC_BG);
   /* the console's glow, always: under a picture it is barely there, with
    * none it is the page */
   vs_shadow(560, 60 + dy * 0.3f, 520, 420, 210, 180, hm_tint(con, 46));
   if (!has)
   {
      vs_shadow(600, 110 + dy * 0.3f, 300, 300, 150, 150, hm_tint(con, 40));
      vs_icon(VS_I_CART, 760, 250 + dy * 0.3f, 300, VS_HEX(0xFFFFFF, 14));
   }
   /* out of focus, under the sharp picture or alone */
   if (g_hm_blur && g_hm_blur_rom == rom &&
       (mode == PCFG_HOMEBG_EDGE || mode == PCFG_HOMEBG_BLUR))
   {
      float a = clip ? g_hm_clip.a : still ? g_hm_pic.a : 0.0f;
      if (still && g_hm_pic.a > a)
         a = g_hm_pic.a;
      if (mode == PCFG_HOMEBG_EDGE)
         a *= 0.75f;
      if (a > 0.5f)
         hm_cover_draw(g_hm_blur, HM_BLUR_W, HM_BLUR_H, a, 1);
   }
   if (mode != PCFG_HOMEBG_OFF)
   {
      if (g_hm_pic.old && g_hm_pic.old_rom == rom && g_hm_pic.old_a > 0.5f)
      {
         if (g_hm_pic.old_state == 3)
            vs_img_draw(g_hm_pic.old, 0, 0, VS_W, VS_H,
                        VS_HEX(0xFFFFFF, (int)g_hm_pic.old_a), 1);
         else
            hm_scene_draw(g_hm_pic.old, g_hm_pic.old_w, g_hm_pic.old_h,
                          g_hm_pic.old_a, 0);
      }
      /* (a preview in full covers its still: drawn once) */
      if (still && !(clip && g_hm_clip.a >= 254.0f))
         hm_scene_draw(g_hm_pic.img, g_hm_pic.w, g_hm_pic.h, g_hm_pic.a, 0);
      else if (g_hm_pic.rom == rom && g_hm_pic.state == 3)
      {
         int bh = VS_W * g_hm_pic.h / (g_hm_pic.w ? g_hm_pic.w : 1);
         vs_img_draw(g_hm_pic.img, 0, (VS_H - bh) * 0.5f, VS_W, bh,
                     VS_HEX(0xFFFFFF, (int)g_hm_pic.a), 1);
      }
      else if (g_hm_pic.rom == rom && g_hm_pic.state == 2 && g_hero &&
               g_hero_idx == rom && g_hero_state > 0)
      {
         int bh = (int)((long)480 * g_hero_h / (g_hero_w ? g_hero_w : 1));
         vid_image(0, (272 - bh) / 2, 480, bh, g_hero, g_hero_tex, g_hero_tex,
                   g_hero_w, g_hero_h, (int)g_hm_pic.a);
      }
      /* the preview, over the still it ends on */
      if (clip)
         hm_scene_draw(g_hm_clip.tex[g_hm_clip.shown], (int)g_hm_clip.w,
                       (int)g_hm_clip.h, g_hm_clip.a, g_hm_clip.vid);
   }
   /* veils: dark under the words on the left, under the row at the top and
    * under the buttons at the bottom */
   if (has && mode == PCFG_HOMEBG_EDGE)
   {
      vs_grad_h(0, 0, 660, VS_H, VS_HEX(0x060914, 225), VS_HEX(0x060914, 0));
      vs_grad_v(0, 0, VS_W, 210, VS_HEX(0x060914, 175), VS_HEX(0x060914, 0));
      vs_grad_v(0, 340, VS_W, VS_H - 340, VS_HEX(0x060914, 0),
                VS_HEX(0x060914, 232));
   }
   else if (has && mode == PCFG_HOMEBG_BLUR)
   {
      vs_grad_h(0, 0, VS_W, VS_H, VS_HEX(0x060914, 190), VS_HEX(0x060914, 60));
      vs_grad_v(0, 290, VS_W, VS_H - 290, VS_HEX(0x060914, 0),
                VS_HEX(0x060914, 215));
   }
   else
   {
      vs_grad_h(0, 0, VS_W, VS_H, VS_HEX(0x060914, 250),
                VS_HEX(0x060914, has ? 70 : 40));
      vs_grad_v(0, 0, VS_W, 250, VS_HEX(0x060914, 226), VS_HEX(0x060914, 0));
      vs_grad_v(0, 290, VS_W, VS_H - 290, VS_HEX(0x060914, 0),
                VS_HEX(0x060914, 246));
   }
}

/* where the detail's button row ends this frame */
static float g_hm_btn_end;

/* The home page's pad hints: real glyphs for the four face buttons, small
 * key caps for START, SELECT and the shoulders (the icon set has no
 * drawing of those).  Left-aligned with the page, y fixed. */
#define HM_HINT_Y 514
static float hm_cap(float x, float y, const char *t)
{
   float w = vs_text_w(VS_CAPTION, t) + 14;
   vs_rrect(x, y - 1, w, 26, 8, HC_GLASS_HI);
   vs_text(VS_CAPTION, x + 7, y, t, HC_TEXT2);
   return x + w + 6;
}
/* the space after a hint's word: 26, less when the line would leave the screen (Text size Large) */
static float g_hm_hint_gap = 26;
static float hm_hint_word(float x, float y, const char *t)
{
   vs_text(VS_CAPTION, x, y, t, HC_TEXT2);
   return x + vs_text_w(VS_CAPTION, t) + g_hm_hint_gap;
}
static void hm_home_hints(void)
{
   float x = HM_X, y = HM_HINT_Y;
   vs_rrect(HM_X - 14, y - 4, VS_W - 2 * HM_X + 28, 32, 16, HC_GLASS);
   if (g_pick_on)
   {
      /* the open list's own buttons (hm_pick_pad): the console moves live as the highlight does */
      g_hm_hint_gap = 26;
      x = hm_cap(x, y, "UP");
      x = hm_cap(x, y, "DOWN");
      x = hm_hint_word(x, y, tr("home.step"));
      x = hm_cap(x, y, "L / R");
      x = hm_hint_word(x, y, tr("home.next"));
      vs_icon(VS_I_BTN_X, x + 10, y + 12, 22, HC_TEXT2);
      x = hm_hint_word(x + 26, y, tr("home.keep"));
      vs_icon(VS_I_BTN_O, x + 10, y + 12, 22, HC_TEXT2);
      hm_hint_word(x + 26, y, tr("home.cancel"));
      return;
   }
   /* Text size Large: the line is wider than the screen at the usual spaces, so the five spaces after
    * its words shrink to what fits (at Normal it fits and nothing moves).  A language whose words are
    * longer still leaves out SELECT Views (the tabs at the top are the views, and a tap picks one),
    * then SELECT + Square Lists, rather than run off the screen or shrink the words. */
   int views = 1, lists = 1;
   {
      const char *find = g_find[0] ? tr("home.clear") : tr("home.find");
      const float wv = vs_text_w(VS_CAPTION, "SELECT") + 14 + 6 + vs_text_w(VS_CAPTION, tr("home.views"));
      const float wl = vs_text_w(VS_CAPTION, "SELECT +") + 14 + 6 + 26 + vs_text_w(VS_CAPTION, tr("home.lists"));
      const float wx = 26 + vs_text_w(VS_CAPTION, tr("home.scrape")) + vs_text_w(VS_CAPTION, "L / R") + 14 + 6 +
                       vs_text_w(VS_CAPTION, tr("home.console"));
      float w = 3 * 26 + wx + vs_text_w(VS_CAPTION, tr("home.play")) + vs_text_w(VS_CAPTION, tr("home.star")) +
                vs_text_w(VS_CAPTION, find) + vs_text_w(VS_CAPTION, tr("home.settings")) +
                vs_text_w(VS_CAPTION, "START") + (14 + 6) + wv + wl;
      float gap = (VS_W - 2 * HM_X - w) / 7;
      if (gap < 8)
      {
         views = 0;
         w -= wv;
         gap = (VS_W - 2 * HM_X - w) / 6;
      }
      if (gap < 8)
      {
         lists = 0;
         w -= wl;
         gap = (VS_W - 2 * HM_X - w) / 5;
      }
      g_hm_hint_gap = gap >= 26 ? 26 : gap < 8 ? 8 : gap;
      if (i18n_audit_on && (!views || !lists) && vid_text_pct() <= 100)
         fprintf(stderr, "EVT i18n: home hint line too wide, %s left out\n", !lists ? "Views and Lists" : "Views");
   }
   vs_icon(VS_I_BTN_X, x + 10, y + 12, 22, HC_TEXT2);
   x = hm_hint_word(x + 26, y, tr("home.play"));
   vs_icon(VS_I_BTN_SQ, x + 10, y + 12, 22, HC_TEXT2);
   x = hm_hint_word(x + 26, y, tr("home.star"));
   vs_icon(VS_I_BTN_O, x + 10, y + 12, 22, HC_TEXT2);
   x = hm_hint_word(x + 26, y, g_find[0] ? tr("home.clear") : tr("home.find"));
   if (views)
   {
      x = hm_cap(x, y, "SELECT");
      x = hm_hint_word(x, y, tr("home.views"));
   }
   if (lists)
   {
      x = hm_cap(x, y, "SELECT +");
      vs_icon(VS_I_BTN_SQ, x + 10, y + 12, 22, HC_TEXT2);
      x = hm_hint_word(x + 26, y, tr("home.lists"));
   }
   vs_icon(VS_I_BTN_TRI, x + 10, y + 12, 22, HC_TEXT2);
   x = hm_hint_word(x + 26, y, tr("home.scrape"));
   x = hm_cap(x, y, "L / R");   /* the console: its pill carries the name */
   x = hm_hint_word(x, y, tr("home.console"));
   x = hm_cap(x, y, "START");
   hm_hint_word(x, y, tr("home.settings"));
}

/* ---- the console picker's table ----------------------------------------
 *
 * The consoles the picker lists: the ONE place to say which consoles the
 * Home offers (the order is alphabetical by name: hm_con_at).  A console joins the
 * library with one line here (plus its skin in ui_psp.c); one that is not
 * compiled into a build is left out of the line with its #if.  Names come
 * from the skins (full name; the short id when the pill cannot hold it). */
static const signed char HM_CON_ORDER[] = {
   FE_CONSOLE_GBA, FE_CONSOLE_GB, FE_CONSOLE_GBC, FE_CONSOLE_SNES,
   FE_CONSOLE_NES, FE_CONSOLE_WSWAN,
   FE_CONSOLE_MD, FE_CONSOLE_SMS, FE_CONSOLE_GG, FE_CONSOLE_SG, FE_CONSOLE_SCD,
};
#define HM_CON_COUNT ((int)(sizeof(HM_CON_ORDER) / sizeof(HM_CON_ORDER[0])))

/* The rows the picker shows.  (The host twin can add rows that repeat the
 * table, GBADHOC_PICKER_ROWS=n, to test the list scrolling with more consoles
 * than the build has yet; a Vita build always shows the table.) */
static int hm_con_n(void)
{
#ifndef __vita__
   static int extra = -1;
   if (extra < 0)
   {
      const char *e = getenv("GBADHOC_PICKER_ROWS");
      extra = e ? atoi(e) : 0;
      if (extra < 0 || extra > 20)
         extra = 0;
   }
   return HM_CON_COUNT + extra;
#else
   return HM_CON_COUNT;
#endif
}
/* The list is ALPHABETICAL by the full name the rows show, without regard to
 * case ("Game Boy", "Game Boy Advance", "Game Boy Color", "Game Gear", ...):
 * HM_CON_ORDER above is only the set of consoles; the order is made once from
 * the skins' names, so a console added to the table lands in its place and a
 * renamed one moves with its name. */
static int hm_con_at(int row)
{
   static signed char sorted[HM_CON_COUNT];
   static int done;
   if (!done)
   {
      int i, j;
      for (i = 0; i < HM_CON_COUNT; i++)
      {
         int c = HM_CON_ORDER[i];
         for (j = i; j > 0 && strcasecmp(skin_of(sorted[j - 1])->full,
                                         skin_of(c)->full) > 0; j--)
            sorted[j] = sorted[j - 1];
         sorted[j] = (signed char)c;
      }
      done = 1;
   }
   return sorted[row % HM_CON_COUNT];
}

static int hm_con_row(int console)       /* its row in the picker, or 0 */
{
   int i;
   for (i = 0; i < hm_con_n(); i++)
      if (hm_con_at(i) == console)
         return i;
   return 0;
}

/* Games found for a console: the one on screen from the scan in hand, the
 * others from what the last walk of the folders put in their caches (one
 * walk lists every console).  -1 = not known. */
static int hm_con_games(int console, int n_scan)
{
   if (console == g_pcfg.console)
      return n_scan;
   return g_rom_cache[console].valid ? g_rom_cache[console].n : -1;
}

/* where the pill is (native px), for the list that drops from it */
static float g_pick_px, g_pick_pw, g_pick_py;

/* A small filled caret, pointing down (or up). */
static void hm_caret(float cx, float cy, float w, int up, uint32_t c)
{
   int k, rows = (int)(w / 4);        /* 2 px rows, 2 px less each side */
   for (k = 0; k < rows; k++)
      vs_rect(cx - (w - 4.0f * k) * 0.5f,
              up ? cy + rows - 2 - 2.0f * k : cy - rows + 2.0f * k,
              w - 4.0f * k, 2, c);
}

/* ---- the top bar -------------------------------------------------------- */

static float hm_topbar(float dy, int n_scan)
{
   float x = HM_X, y = 18 + dy, right;

   /* Games | Starred | Recent: SELECT steps through them (Recent once a
    * game has been played), a tap goes straight to one. */
   {
      static const int TAB_ICON[3] = { VS_I_CART, VS_I_STAR, VS_I_REFRESH };
      int t, on = browser_tab();
      for (t = 0; t < 3; t++)
      {
         if (t == on)
            vs_rrect(x, y + 2, 46, 34, 17, HC_GLASS_HI);
         vs_icon(TAB_ICON[t], x + 23, y + 19, 24, t == on ? HC_TEXT : HC_TEXT3);
         /* touch: 96 px tall from the screen's top edge */
         UI_TCH_BTN(t == on ? 0 : BROWSER_TAB_BUTTON(t), (int)(x / 2), 0, 23, 48);
         x += 50;
      }
      /* Most played, Not played yet, a collection or a playlist: its name
       * follows the three (SELECT steps through them all) */
      if (on == 3)
      {
         char nm[64];
         snprintf(nm, sizeof(nm), "%s", lib_view_name(g_view_kind, g_view_which));
         vs_text_fit(VS_SUB, nm, 230);
         vs_text(VS_SUB, x, y, nm, HC_TEXT);
         x += vs_text_w(VS_SUB, nm) + 14;
      }
   }

   /* the right first: settings, the time, the battery, and the search,
    * whose icon starts at right - 102: the pill ends before it */
   {
      /* one glass plate under search, settings, the time and the battery */
      float left = hm_status_x(VS_W - HM_X) - 102.0f;
      vs_rrect(left, y + 2, VS_W - HM_X + 22 - left, 34, 17, HC_GLASS_HI);
   }
   right = hm_status(VS_W - HM_X, y);

   /* THE CONSOLE: one pill, the console in use.  TRIANGLE (or a tap on it)
    * drops the list of them from under it (hm_pick_draw).  The full name
    * where it fits, the short one where it does not. */
   {
      const ui_skin *sk = skin_of(g_pcfg.console);
      char name[48];
      float px = x, avail = right - 106 - 8 - px, pw, tw;
      snprintf(name, sizeof(name), "%s", sk->full);
      tw = vs_text_w(VS_LABEL, name);
      pw = 16 + tw + 8 + 12 + 16;
      if (pw > avail)
      {
         snprintf(name, sizeof(name), "%s", sk->id);
         tw = vs_text_w(VS_LABEL, name);
         pw = 16 + tw + 8 + 12 + 16;
      }
      if (pw > avail)
      {
         vs_text_fit(VS_LABEL, name, avail - 52);
         tw = vs_text_w(VS_LABEL, name);
         pw = 16 + tw + 8 + 12 + 16;
      }
      vs_rrect(px, y + 2, pw, 34, 17, HC_GLASS_HI);
      if (g_pick_on)
         vs_rrect_line(px, y + 2, pw, 34, 17, 2, hm_tint(g_pcfg.console, 200));
      vs_text(VS_LABEL, px + 16, y + 4, name, HC_TEXT);
      hm_caret(px + pw - 22, y + 19, 12, g_pick_on, HC_TEXT2);
      UI_TCH_BTN(BROWSER_CON_BUTTON, (int)(px / 2), 0,
                 (int)((pw + 2) / 2), 48);
      g_pick_px = px;
      g_pick_pw = pw;
      g_pick_py = y + 36;
      {
         /* (the harness: where the pill is, logged when it moves) */
         static int lx = -1, lw = -1, lr = -1;
         if (lx != (int)(px / 2) || lw != (int)(pw / 2) ||
             lr != (int)((right - 102) / 2))
         {
            lx = (int)(px / 2);
            lw = (int)(pw / 2);
            lr = (int)((right - 102) / 2);
            fe_evt("hm_pill x=%d w=%d search=%d name=\"%s\" avail=%d", lx, lw, lr, name, (int)avail);
         }
      }
   }

   x = right;
   vs_icon(VS_I_GEAR, x - 30, y + 19, 26, HC_TEXT2);
   VS_TCH_BTN(PSP_CTRL_START, x - 54, 0, 52, 96);
   vs_icon(VS_I_SEARCH, x - 80, y + 19, 26, HC_TEXT2);
   VS_TCH_BTN(BROWSER_FIND_BUTTON, x - 106, 0, 52, 96);
   if (g_find[0])
   {
      /* The search in force, as a chip under the tabs: what was looked
       * for, how many of the console's games it shows, and its X.  A tap
       * on the words edits the search, on the X clears it. */
      char find[96], count[32];
      float count_x, qx = HM_X + 20;
      snprintf(count, sizeof(count), tr("home.of"), view_count(n_scan), scope_count(n_scan));
      count_x = 414 - vs_text_w(VS_CAPTION, count);
      vs_rrect(HM_X - 12, y + 38, 478 - HM_X, 24, 12, HC_GLASS);
      vs_icon(VS_I_SEARCH, HM_X + 6, y + 50, 16, HC_TEXT2);
      snprintf(find, sizeof(find), "\"%s\"", g_find);
      vs_text_fit(VS_CAPTION, find, count_x - qx - 14);
      vs_text(VS_CAPTION, qx, y + 39, find, HC_TEXT);
      vs_text(VS_CAPTION, count_x, y + 39, count, HC_TEXT2);
      VS_TCH_BTN(BROWSER_FIND_BUTTON, HM_X, y + 46, 380, 20);
      vs_icon(VS_I_CLOSE, 446, y + 50, 16, HC_TEXT);
      VS_TCH_BTN(PSP_CTRL_CIRCLE, 426, y + 46, 40, 20);
   }
   {
      int seen = 0, total = 0, have = 0;
      if (ui_cover_progress(&seen, &total, &have))
      {
         char status[64];
         snprintf(status, sizeof(status), tr("home.checking_covers_of"), seen, total);
         vs_text(VS_CAPTION, VS_W - HM_X - vs_text_w(VS_CAPTION, status),
                 y + 44, status, HC_TEXT2);
      }
   }
   return y;
}

/* ---- the console picker: the list that drops from the pill -------------
 *
 * Every console in HM_CON_ORDER, one row each: its colour, its name, and how
 * many games it has (dimmed at 0, still a row you can land on).  The
 * highlighted row IS the console on screen: each move switches the library
 * behind it at once (the same switch as ever, rescanning and writing
 * config.ini only once the list has rested).  It opens on TRIANGLE with the
 * active console highlighted, moves on TRIANGLE / DOWN, back on UP, and
 * closes by itself 1.2 s after the last move (opened by a finger it waits
 * for the tap instead: a row, or beside it to close; a drag scrolls it).
 * Unfolds from the pill's lower edge, so the pill is never covered. */
#define HM_PICK_ROW   52
#define HM_PICK_PAD   10
#define HM_PICK_HOLD  72          /* frames: 1.2 s at 60 Hz */

static float g_pick_scr;          /* the first visible row (fractional)   */
static float g_pick_hy;           /* the highlight's offset in the panel  */
static int   g_pick_snap;         /* put the highlight in place at once    */
static float g_pick_drag;         /* rows a finger has dragged the list by  */
static int   g_pick_open_con;     /* the console in use when the list opened (CIRCLE goes back to it) */
static int   g_pick_touch;        /* opened by a finger: it stays open until
                                   * a tap (no 1.2 s close under a finger
                                   * that is still looking for its row)     */

/* How many rows fit between the pill and the hint line. */
static int hm_pick_vis(void)
{
   int fit = (int)((VS_H - 44 - (g_pick_py + 8) - 2 * HM_PICK_PAD) /
                   HM_PICK_ROW);
   return fit < hm_con_n() ? (fit < 2 ? 2 : fit) : hm_con_n();
}

static void hm_pick_draw(int n_scan)
{
   int i, vis = hm_pick_vis();
   float a, w, h, x, y, aa, cw = 0, target;
   char cnt[16];

   hm_ease(&g_pick_a, g_pick_on ? 1.0f : 0.0f, 0.34f);
   if (g_pick_a <= 0.0f)
      return;
   a = g_pick_a;
   aa = a * 1.5f > 1.0f ? 1.0f : a * 1.5f;          /* text and fill: fade */
   for (i = 0; i < hm_con_n(); i++)
   {
      float t = vs_text_w(VS_LABEL, skin_of(hm_con_at(i))->full);
      if (t > cw)
         cw = t;
   }
   w = 24 + 14 + 14 + cw + 36 + 56 + 26;     /* edge, dot, gap, name, gap,
                                               * count, edge             */
   if (w < g_pick_pw)
      w = g_pick_pw;
   h = vis * HM_PICK_ROW + 2 * HM_PICK_PAD;
   x = g_pick_px;
   if (x + w > VS_W - HM_X + 12)
      x = VS_W - HM_X + 12 - w;
   y = g_pick_py + 8;

   /* the rows that show: the highlighted one stays in view */
   target = (float)g_pick_sel - (vis - 1) * 0.5f;
   if (target > hm_con_n() - vis)
      target = (float)(hm_con_n() - vis);
   if (target < 0)
      target = 0;
   {
      /* a finger's drag moves the rows from there, within the list */
      float base = target;
      target += g_pick_drag;
      if (target > hm_con_n() - vis)
         target = (float)(hm_con_n() - vis);
      if (target < 0)
         target = 0;
      g_pick_drag = target - base;
   }
   if (g_pick_snap)
      g_pick_scr = target;
   else
      hm_ease(&g_pick_scr, target, 0.4f);
   {
      float hy = ((float)g_pick_sel - g_pick_scr) * HM_PICK_ROW;
      if (g_pick_snap)
         g_pick_hy = hy;
      else
         hm_ease(&g_pick_hy, hy, 0.45f);
      g_pick_snap = 0;
   }

   /* unfolding: the panel is cut to what has come down so far */
   vs_clip(0, y - 2, VS_W, h * a + 30);
   vs_shadow(x, y, w, h, 18, 28, VS_HEX(0x000000, (int)(150 * aa)));
   vs_rrect(x, y, w, h, 18, VS_HEX(0x0D1428, (int)(246 * aa)));
   vs_rrect_line(x, y, w, h, 18, 2, VS_HEX(0xFFFFFF, (int)(40 * aa)));
   vs_clip(x, y, w, h * a);
   {
      /* the highlight, in the console's colour at its edge */
      float hy = y + HM_PICK_PAD + g_pick_hy;
      const ui_skin *ss = &SKIN_DARK[hm_con_at(g_pick_sel)];
      vs_rrect(x + 8, hy, w - 16, HM_PICK_ROW - 4, 14,
               VS_ALPHA(HC_GLASS_HI, (int)(70 * aa)));
      vs_rrect(x + 8, hy + 8, 5, HM_PICK_ROW - 20, 2,
               VS_HEX(((ss->accent >> 11) << 19) | (((ss->accent >> 5) & 63) << 10) |
                      ((ss->accent & 31) << 3), (int)(255 * aa)));
   }
   for (i = 0; i < hm_con_n(); i++)
   {
      int c = hm_con_at(i), games = hm_con_games(c, n_scan);
      int on = i == g_pick_sel, none = games == 0;
      float ry = y + HM_PICK_PAD + ((float)i - g_pick_scr) * HM_PICK_ROW;
      float ty, cy = ry + (HM_PICK_ROW - 4) * 0.5f;
      const ui_skin *ss = &SKIN_DARK[c];
      uint32_t ink = on ? (none ? HC_TEXT2 : HC_TEXT)
                        : (none ? HC_TEXT3 : HC_TEXT2);
      uint32_t dot = VS_HEX(((ss->accent >> 11) << 19) |
                            (((ss->accent >> 5) & 63) << 10) |
                            ((ss->accent & 31) << 3), 255);
      int face = on ? VS_LABEL : VS_BODY;
      if (ry + HM_PICK_ROW < y || ry > y + h)
         continue;
      if (none)
      {
         ink = VS_ALPHA(ink, on ? 190 : 150);
         dot = VS_ALPHA(dot, 110);
      }
      ink = VS_ALPHA(ink, (int)(((ink >> 24) & 0xFF) * aa));
      dot = VS_ALPHA(dot, (int)(((dot >> 24) & 0xFF) * aa));
      ty = cy - vs_line_h(face) * 0.5f;
      vs_circle(x + 36, cy, 6, dot);
      vs_text(face, x + 56, ty, ss->full, ink);
      if (games >= 0)
      {
         snprintf(cnt, sizeof(cnt), "%d", games);
         vs_text_r(VS_BODY, x + w - 26, cy - vs_line_h(VS_BODY) * 0.5f, cnt,
                   VS_ALPHA(none ? HC_TEXT3 : HC_TEXT2,
                            (int)((none ? 150 : 255) * aa)));
      }
   }
   if (g_pick_scr > 0.05f)
      hm_caret(x + w * 0.5f, y + 8, 12, 1, VS_ALPHA(HC_TEXT3, (int)(200 * aa)));
   if (g_pick_scr < hm_con_n() - vis - 0.05f)
      hm_caret(x + w * 0.5f, y + h - 8, 12, 0, VS_ALPHA(HC_TEXT3, (int)(200 * aa)));
   vs_clip_off();

   /* the finger: a tap beside the list closes it (the whole screen, first
    * so that everything after answers before it), a row is that console */
   if (g_pick_on)
   {
      UI_TCH_BTN(BROWSER_CON_BUTTON, 0, 0, VID_SCR_W, VID_SCR_H);
      for (i = 0; i < hm_con_n(); i++)
      {
         float r0 = y + HM_PICK_PAD + ((float)i - g_pick_scr) * HM_PICK_ROW;
         float r1 = r0 + HM_PICK_ROW;
         if (i == 0)
            r0 -= HM_PICK_PAD;
         if (i == hm_con_n() - 1)
            r1 += HM_PICK_PAD;
         if (r0 < y)
            r0 = y;
         if (r1 > y + h)
            r1 = y + h;
         if (r1 - r0 >= 8)
            tch_add(TCH_K_BTN, i + 1, BROWSER_CON_BUTTON, (int)(x / 2),
                    (int)(r0 / 2), (int)(w / 2), (int)((r1 - r0) / 2));
      }
   }
}

/* ---- the row ------------------------------------------------------------ */

static float g_hm_label_a;          /* the focused name's fade               */
static int g_hm_label_for = -1;

static void hm_row(const char *rom_dir, int cur, int n, float dy, int idle)
{
   int k, first = cur > 0 ? -1 : 0;
   float tx = HM_X;
   int rom_cur = view_rom(cur);

   if (g_hm_label_for != rom_cur)
   {
      g_hm_label_for = rom_cur;
      g_hm_label_a = 0.0f;
   }
   hm_ease(&g_hm_label_a, 255.0f, 0.25f);

   /* the targets: the focused tile at HM_X, its name after it, then the
    * rest; one before it, leaving to the left */
   for (k = first; k < 10 && (n <= 10 ? k < n : 1); k++)
   {
      int vi = cur + k, rom;
      float s = k == 0 ? HM_BIG : HM_SMALL, target;
      hm_tile *t;
      if (n > 10)
         vi = ((vi % n) + n) % n;
      else if (vi < 0 || vi >= n)
         continue;
      rom = view_rom(vi);
      if (k < 0)
         target = HM_X - HM_GAP - HM_SMALL - 40;
      else
         target = tx;
      t = hm_tile_find(rom);
      t->seen = (int)g_hm_frame;
      if (t->x < -0.5f)
      {
         t->x = target;
         t->s = s;
      }
      hm_ease(&t->x, target, 0.28f);
      hm_ease(&t->s, s, 0.28f);
      {
         float y = HM_ROW_Y + dy + (HM_BIG - t->s) * 0.5f;
         float x = t->x;
         int a = k < 0 ? 110 : 255;
         if (x > VS_W)
            break;
         if (k == 0)
            hm_select_under(t, x, y, g_hm_label_a);
         if (t->state == 1 && t->img)
         {
            /* a cartridge's picture carries its own shadow */
            if (!g_pcfg.ui_carts)
               vs_shadow(x, y + 6, t->s, t->s, t->s * 0.125f, 10,
                         VS_HEX(0x000000, 90));
            vs_img_draw(t->img, x, y, t->s, t->s, VS_HEX(0xFFFFFF, a), 1);
            if (g_pcfg.ui_carts && t->blank)
               hm_cart_name(x, y, t->s, rom, (uint32_t)a);
         }
         else
            hm_card(x, y, t->s, rom, (uint32_t)a);
         if (g_roms[rom].is_fav)
         {
            vs_circle(x + t->s - 16, y + 16, 13, VS_HEX(0x060914, 170));
            vs_icon(VS_I_STAR, x + t->s - 16, y + 16, 16,
                    VS_ALPHA(hm_tint(g_pcfg.console, 255), 255));
         }
         if (k == 0 && g_pcfg.ui_select == PCFG_SELECT_FRAME)
            vs_rrect_line(x - 6, y - 6, t->s + 12, t->s + 12, 22, 3,
                          HC_TEXT);
         /* the tile: a tap selects it, the focused one plays */
         if (k >= 0)
            UI_TCH_ROW(vi, (int)(x / 2), (int)(y / 2), (int)(t->s / 2) + 2,
                       (int)(t->s / 2));
      }
      /* (the focused name is under the row, once: hm_focus) */
      if (k == 0)
         tx = t->x + t->s + 26;
      else if (k > 0)
         tx += HM_SMALL + HM_GAP;
   }
   (void)rom_dir; (void)idle;
}

/* ---- the focused game --------------------------------------------------- */

static int g_hm_states_for = -1;      /* the game the counts below are for */
static int g_hm_states_n;             /* how many slots hold a state       */

/* The focused game's lines from gamedb.h, looked up once per game: by its
 * file name, else (GBA) by the No-Intro name of its header's code. */
static int g_hm_blurb_for = -1;
static char g_hm_blurb[400];

static const char *hm_blurb(const char *rom_dir, int rom)
{
   unsigned long long began = md_begin();
   const hm_meta *m = hm_metadata(rom);
   if (m)
   {
      g_hm_blurb_for = rom;
      memcpy(g_hm_blurb, m->value.blurb, sizeof(g_hm_blurb));
   }
   (void)rom_dir;
   md_end(MD_DESCRIPTION, began);
   return g_hm_blurb_for == rom ? g_hm_blurb : "";
}

/* A chip of the lines under the name: it starts a second line rather than
 * reach past `right`. */
static void hm_chip_flow(float *x, float *y, float right, const char *t,
                         uint32_t fill, uint32_t ink)
{
   if (*x > HM_X && *x + vs_text_w(VS_CAPTION, t) + 26 > right)
   {
      *x = HM_X;
      *y += 38;
   }
   *x = hm_chip(*x, *y, t, fill, ink);
}

/* The description's first lines as the reader saved them (ui_vita_reader.h):
 * the translation into the interface's language, else ScreenScraper's
 * text.  Read once per game; g_hm_desc_for = -1 reads it again. */
static int g_hm_desc_for = -1;
static char g_hm_desc[400];

static void hm_cart_stem(int rom, char *out, size_t cap);

static const char *hm_desc_saved(int rom)
{
   extern char g_dir_base[];
   char path[700], stem[256], tail[24];
   int l = i18n_current(), pass;
   if (g_hm_desc_for == rom)
      return g_hm_desc;
   g_hm_desc_for = rom;
   g_hm_desc[0] = '\0';
   hm_cart_stem(rom, stem, sizeof(stem));
   if (l == I18N_PTBR) snprintf(tail, sizeof(tail), "pt-BR.tr");
   else if (l == I18N_ZHS) snprintf(tail, sizeof(tail), "zh-CN.tr");
   else snprintf(tail, sizeof(tail), "%s.tr", i18n_code[l]);
   for (pass = 0; pass < 2 && !g_hm_desc[0]; pass++)
   {
      FILE *f;
      size_t n = 0, i;
      snprintf(path, sizeof(path), "%s/desc/%s.%s", g_dir_base, stem,
               pass ? "txt" : tail);
      f = fopen(path, "rb");
      if (!f)
         continue;
      if (pass)                              /* the language's line */
         while ((int)(i = (size_t)fgetc(f)) != EOF && (int)i != '\n')
            ;
      n = fread(g_hm_desc, 1, sizeof(g_hm_desc) - 1, f);
      fclose(f);
      /* (never half a character) */
      if (n == sizeof(g_hm_desc) - 1)
      {
         while (n && ((unsigned char)g_hm_desc[n - 1] & 0xC0) == 0x80)
            n--;
         if (n && (unsigned char)g_hm_desc[n - 1] >= 0xC0)
            n--;
      }
      g_hm_desc[n] = '\0';
      for (i = 0; i < n; i++)
         if (g_hm_desc[i] == '\n' || g_hm_desc[i] == '\r')
            g_hm_desc[i] = ' ';
   }
   return g_hm_desc;
}

/* The window with what the game is, at the lower right; a tap opens the
 * whole text. */
static void hm_blurb_box(const char *blurb, float dy, int a)
{
   float y = HM_BOX_Y + dy, lh = (float)vs_line_h(VS_CAPTION) + 2.0f;
   int lines = (int)((HM_BOX_H - 20) / lh);
   vs_rrect(HM_BOX_X, y, HM_BOX_W, HM_BOX_H, 18, VS_HEX(0x060914, 190));
   vs_rrect(HM_BOX_X, y, HM_BOX_W, HM_BOX_H, 18, HC_GLASS);
   vs_text_wrap(VS_CAPTION, HM_BOX_X + 16, y + 10, HM_BOX_W - 32,
                lines < 1 ? 1 : lines, 2, blurb, VS_HEX(0xC9CFE0, a));
   UI_TCH_BTN(BROWSER_READ_BUTTON, HM_BOX_X / 2, (int)(y / 2), HM_BOX_W / 2,
              HM_BOX_H / 2);
}

/* The focused game's name in `room` pixels: a longer one waits, runs to its
 * end, waits again and starts over. */
static void hm_title(float x, float y, float room, int rom, const char *title,
                     uint32_t ink)
{
   static int for_rom = -1;
   static unsigned since;
   float over = vs_text_w(VS_TITLE, title) - room, run, k, cycle;
   if (rom != for_rom)
   {
      for_rom = rom;
      since = g_hm_frame;
   }
   if (over <= 0)
   {
      vs_text(VS_TITLE, x, y, title, ink);
      return;
   }
   run = over / 0.8f;                          /* frames, at 48 px a second */
   cycle = 90 + run + 90;
   k = fmodf((float)(g_hm_frame - since), cycle);
   k = k < 90 ? 0 : k < 90 + run ? (k - 90) * 0.8f : over;
   vs_clip(x, y - 4, room, (float)vs_line_h(VS_TITLE) + 8);
   vs_text(VS_TITLE, x - floorf(k), y, title, ink);
   vs_clip_off();
}

static void hm_focus(const char *rom_dir, int rom, float dy, int idle)
{
   char title[80], buf[48], sub[64];
   int has_sub;
   const char *blurb = idle >= IDLE_SELECTED ? hm_blurb(rom_dir, rom)
      : g_hm_blurb_for == rom ? g_hm_blurb : "";
   float x, y = HM_TITLE_Y + dy;
   float right;
   int la = (int)g_hm_label_a;

   const hm_meta *m = hm_metadata(rom);
   unsigned long long meta_t;
   if (idle >= IDLE_SELECTED ? hm_desc_saved(rom)[0]
                             : g_hm_desc_for == rom && g_hm_desc[0])
      blurb = g_hm_desc;
   right = blurb[0] ? HM_BOX_X - 16.0f : (float)(VS_W - HM_X);
   meta_t = md_begin();
   if (m)
   {
      int s;
      g_hm_states_for = rom;
      g_hm_states_n = 0;
      (void)home_cached_states(rom);
      for (s = 0; s < PSP_STATE_SLOT_COUNT; s++)
         g_hm_states_n += g_browser_state_exists[s] ? 1 : 0;
   }
   else { g_hm_states_for = -1; g_hm_states_n = 0; }
   md_end(MD_META, meta_t);

   rom_display_name(&g_roms[rom], title, sizeof(title), 1);
   /* Games of the list that share this name show their file name under it
    * (names_subtitle, GitHub #16); the title moves up so the chips below
    * stay where they were. */
   has_sub = names_subtitle(rom, sub, sizeof(sub));
   if (has_sub)
      y -= 6;
   hm_title(HM_X, y, right - HM_X, rom, title, VS_HEX(0xF5F7FC, la));
   UI_TCH_BTN(PSP_CTRL_CROSS, HM_X / 2, (int)(y / 2), 300, 34);
   if (has_sub)
   {
      vs_text_fit(VS_CAPTION, sub, right - HM_X);
      vs_text(VS_CAPTION, HM_X, y + 48, sub, VS_HEX(0xA7B0C6, la));
   }
   {
      static int last_rom = -1, last_mode = -1, last_sub = -1;
      if (rom != last_rom || g_pcfg.lib_names != last_mode ||
          has_sub != last_sub)
      {
         last_rom = rom;
         last_mode = g_pcfg.lib_names;
         last_sub = has_sub;
         fe_evt("ui_game_name rom=\"%s\" mode=%d title=\"%s\" sub=\"%s\"",
                g_roms[rom].base, g_pcfg.lib_names, title, sub);
      }
   }

   /* what is known about it */
   x = HM_X;
   y += has_sub ? 74 : 60;
   meta_line(&g_roms[rom], buf, sizeof(buf));
   hm_chip_flow(&x, &y, right, buf, HC_GLASS, HC_TEXT2);
   if (m && m->value.battery != ML_UNKNOWN)
      hm_chip_flow(&x, &y, right,
                   m->value.battery == ML_PRESENT ? tr("home.battery_save") : tr("home.no_save_yet"),
                   HC_GLASS, HC_TEXT2);
   if (g_hm_states_for == rom && g_hm_states_n)
   {
      snprintf(buf, sizeof(buf), g_hm_states_n == 1 ? tr("home.save_state")
                                                    : tr("home.save_states"),
               g_hm_states_n);
      hm_chip_flow(&x, &y, right, buf, HC_GLASS, HC_TEXT2);
   }
   if (g_roms[rom].is_fav)
      hm_chip_flow(&x, &y, right, tr("home.starred"),
                   VS_ALPHA(hm_tint(g_pcfg.console, 255), 70), HC_TEXT);
   if (g_roms[rom].play_last)
   {
      /* play_log.h: when, and for how long */
      char when[32], dur[32];
      play_log_when(g_roms[rom].play_last, (uint32_t)plat_wallclock(),
                    when, sizeof(when));
      if (g_roms[rom].play_secs >= 60)
      {
         play_log_duration(g_roms[rom].play_secs, dur, sizeof(dur));
         snprintf(buf, sizeof(buf), tr("home.played"), when, dur);
      }
      else
         snprintf(buf, sizeof(buf), tr("home.played_2"), when);
      hm_chip_flow(&x, &y, right, buf, HC_GLASS, HC_TEXT2);
   }
   if (m && m->value.patch)
      hm_chip_flow(&x, &y, right, m->value.patch == 1 ? tr("home.patched_ips") :
                   m->value.patch == 2 ? tr("home.patched_bps") : tr("home.patched_ups"),
                   HC_GLASS, HC_TEXT2);

   if (blurb[0])
      hm_blurb_box(blurb, dy, la);
   else if (ss_configured())
   {
      /* no lines of it: the reader can still ask for the description */
      float from, top;
      if (x > HM_X &&
          x + vs_text_w(VS_CAPTION, tr("home.description")) + 26 > right)
      {
         x = HM_X;
         y += 38;
      }
      from = x;
      top = y;
      hm_chip_flow(&x, &y, right, tr("home.description"), HC_GLASS, HC_TEXT);
      UI_TCH_BTN(BROWSER_READ_BUTTON, (int)(from / 2), (int)(top / 2),
                 (int)((x - from) / 2), 17);
   }

   /* the buttons */
   y = HM_BTN_Y + dy;
   if (home_has_resume(rom))
   {
      /* Where the game was left: CROSS goes back to it; Start over (UP,
       * or a tap) plays from the battery save as before. */
      x = hm_button(HM_X, y, VS_I_PLAY, tr("home.continue"), 1, PSP_CTRL_CROSS);
      x = hm_button(x, y, VS_I_REFRESH, tr("home.start_over"), 0, BROWSER_FRESH_BUTTON);
   }
   else
      x = hm_button(HM_X, y, VS_I_PLAY, tr("home.play"), 1, PSP_CTRL_CROSS);
   if (g_hm_states_for == rom && g_hm_states_n)
      x = hm_button(x, y, VS_I_LAYERS, tr("home.save_states_2"), 0, PSP_CTRL_DOWN);
   x = hm_button(x, y, g_roms[rom].is_fav ? VS_I_STAR : VS_I_STAR_O, NULL, 0,
                 PSP_CTRL_SQUARE);
   /* a picture of your own for the cover (ui_vita_cover.h) */
   x = hm_button(x, y, VS_I_CAMERA, tr("home.cover"), 0, BROWSER_COVER_BUTTON);
   /* the game's collections (ui_vita_lists.h) */
   x = hm_button(x, y, VS_I_FOLDER, tr("home.lists"), 0, BROWSER_LISTS_BUTTON);
   g_hm_btn_end = x;
}

/* ---- the states, as cards ---------------------------------------------- */

static struct
{
   int rom;
   int status[PSP_STATE_SLOT_COUNT];   /* 0 not read, 1 picture, 2 none    */
   vs_img *img[PSP_STATE_SLOT_COUNT];
   int w[PSP_STATE_SLOT_COUNT], h[PSP_STATE_SLOT_COUNT];
   char when[PSP_STATE_SLOT_COUNT][24];
   unsigned epoch[PSP_STATE_SLOT_COUNT], attempts[PSP_STATE_SLOT_COUNT];
   uint64_t retry_us[PSP_STATE_SLOT_COUNT];
} g_hm_cards = { -1 };

static void hm_cards_drop(void)
{
   int i;
   for (i = 0; i < PSP_STATE_SLOT_COUNT; i++)
   {
      if (g_hm_cards.img[i])
         vs_img_free(g_hm_cards.img[i]);
      g_hm_cards.img[i] = NULL;
      g_hm_cards.status[i] = 0;
      g_hm_cards.when[i][0] = '\0';
      g_hm_cards.epoch[i] = g_hm_cards.attempts[i] = 0;
      g_hm_cards.retry_us[i] = 0;
   }
   g_hm_cards.rom = -1;
}

static void hm_cards_load_one(const char *rom_dir, int rom)
{
   char path[PSP_FILE_PATH_CAP], shot[PSP_STATE_SHOT_PATH_CAP];
   SceIoStat st;
   unsigned w = 0, h = 0;
   int i;
   if (g_hm_cards.rom != rom)
   {
      hm_cards_drop();
      g_hm_cards.rom = rom;
   }
   for (i = 0; i < PSP_STATE_SLOT_COUNT; i++)
      if (!g_hm_cards.status[i])
         break;
   if (i == PSP_STATE_SLOT_COUNT)
      return;
   g_hm_cards.status[i] = 2;
   if (browser_rom_state_path(rom_dir, rom, (unsigned)i + 1, path,
                              sizeof(path)) != 0 ||
       sceIoGetstat(path, &st) < 0)
      return;
   ov_stamp(g_hm_cards.when[i], sizeof(g_hm_cards.when[i]), &st.sce_st_mtime);
   if (hm_scratch() == 0 &&
       psp_state_shot_path(shot, sizeof(shot), path) == 0 &&
       hm_shot_read(shot, g_hm_buf, &w, &h) == 0)
   {
      g_hm_cards.img[i] = vs_img_new((int)w, (int)h);
      if (g_hm_cards.img[i])
      {
         vs_img_set(g_hm_cards.img[i], g_hm_buf, (int)w);
         g_hm_cards.w[i] = (int)w;
         g_hm_cards.h[i] = (int)h;
         g_hm_cards.status[i] = 1;
      }
   }
}

static void hm_cards(const char *rom_dir, int rom, float dy, float lift)
{
   int i;
   float y = VS_H + 42 + dy, x = HM_X, cw = 160, ch = 107;
   if (lift < 0.02f)
      return;
   static int top;
   char head[48];
   psp_state_slot_top(g_browser_state_slot - 1, &top);
   if (PSP_STATE_SLOT_COUNT > PSP_STATE_SLOTS_SHOWN)
      snprintf(head, sizeof(head), tr("home.save_states_of"), top + 1,
               top + PSP_STATE_SLOTS_SHOWN, PSP_STATE_SLOT_COUNT);
   else
      snprintf(head, sizeof(head), tr("home.save_states_2"));
   vs_text(VS_SUB, HM_X, y - 54, head, HC_TEXT);
   for (i = top; i < PSP_STATE_SLOT_COUNT && i < top + PSP_STATE_SLOTS_SHOWN;
        i++)
   {
      int on = g_browser_state_open && g_browser_state_slot == i + 1;
      int have = g_browser_state_exists[i];
      char slot[16];
      if (on)
      {
         vs_shadow(x - 6, y - 6, cw + 12, ch + 12, 18, 14,
                   VS_HEX(0xFFFFFF, 50));
      }
      if (g_hm_cards.rom == rom && g_hm_cards.status[i] == 1 &&
          g_hm_cards.img[i])
      {
         vs_rrect(x, y, cw, ch, 12, VS_HEX(0x000000, 255));
         vs_img_draw(g_hm_cards.img[i], x + 2, y + 2, cw - 4, ch - 4,
                     VS_HEX(0xFFFFFF, 255), 1);
      }
      else
      {
         vs_rrect(x, y, cw, ch, 12, VS_HEX(0x0D1428, 190));
         vs_rrect_line(x, y, cw, ch, 12, 2, VS_HEX(0xFFFFFF, 26));
         vs_icon(have ? VS_I_LAYERS : VS_I_PLUS, x + cw * 0.5f,
                 y + ch * 0.5f, 30, have ? HC_TEXT2 : HC_TEXT3);
      }
      if (on)
         vs_rrect_line(x - 6, y - 6, cw + 12, ch + 12, 18, 3, HC_TEXT);
      snprintf(slot, sizeof(slot), tr("home.slot"), i + 1);
      vs_text(VS_LABEL, x, y + ch + 12, slot, on ? HC_TEXT : HC_TEXT2);
      {
         /* (UX review H6: "12 Nov 2026, 16:06" ran into the next card)
          * the stamp without its year, cut to the card */
         char cap[32];
         const char *t = have ? (g_hm_cards.rom == rom && g_hm_cards.when[i][0]
                                    ? g_hm_cards.when[i] : tr("home.saved"))
                         : (!hm_metadata(rom) || hm_metadata(rom)->value.state[i] == ML_UNKNOWN
                            ? tr("home.checking") : tr("home.empty"));
         char *yr;
         snprintf(cap, sizeof(cap), "%s", t);
         yr = strstr(cap, " 20");
         if (yr && yr[3] >= '0' && yr[3] <= '9' && yr[4] >= '0' && yr[4] <= '9' &&
             yr[5] == ',')
            memmove(yr, yr + 5, strlen(yr + 5) + 1);
         vs_text_fit(VS_CAPTION, cap, (float)cw);
         vs_text(VS_CAPTION, x, y + ch + 42, cap, HC_TEXT3);
      }
      if (g_browser_state_open && !g_shelf_del)
         UI_TCH_ROW(i, (int)(x / 2), (int)(y / 2), (int)(cw / 2),
                    (int)((ch + 60) / 2));
      x += cw + 22;
   }
   (void)rom_dir;
}

/* ---- box art that arrives ---------------------------------------------- */

/* The raw console inventory is independent of Games/Starred and Find. */
static int g_hm_af_n = -1, g_hm_af_first = -1, g_hm_af_con = -1;
static unsigned g_hm_af_revision;
static unsigned g_hm_af_generation;
static int g_hm_af_focus = -1;
static unsigned g_hm_af_retry_polls;

static void hm_art_hand_over(const char *rom_dir, int n)
{
   char (*paths)[PSP_FILE_PATH_CAP * 2];
   const char **pp, **np;
   int i;
   if (!artfetch_active())
   {
      g_hm_af_generation = 0;
      return;
   }
   if (g_hm_af_retry_polls)
   {
      g_hm_af_retry_polls--;
      return;
   }
   if (n < 0 || (g_hm_af_generation && n == g_hm_af_n &&
                g_pcfg.console == g_hm_af_con &&
                g_rom_view_revision == g_hm_af_revision))
      return;
   g_hm_af_generation = 0;
   g_hm_af_focus = -1;
   if (!n)
   {
      g_hm_af_generation = artfetch_list(NULL, NULL, 0);
      if (!g_hm_af_generation)
      {
         g_hm_af_retry_polls = 60;
         return;
      }
      g_hm_af_n = 0;
      g_hm_af_first = -1;
      g_hm_af_con = g_pcfg.console;
      g_hm_af_revision = g_rom_view_revision;
      g_hm_af_focus = -1;
      return;
   }
   paths = malloc((size_t)n * sizeof(*paths));
   pp = (const char **)malloc((size_t)n * sizeof(char *));
   np = (const char **)malloc((size_t)n * sizeof(char *));
   if (paths && pp && np)
   {
      for (i = 0; i < n; i++)
      {
         int r = i;
         if (psp_rom_path_join(paths[i], sizeof(paths[i]), rom_dir,
                               g_roms[r].name) != 0)
            paths[i][0] = '\0';          /* (it cannot be opened: skipped) */
         pp[i] = paths[i];
         np[i] = g_roms[r].base;
      }
      g_hm_af_generation = artfetch_list(pp, np, n);
      if (g_hm_af_generation)
      {
         g_hm_af_n = n;
         g_hm_af_first = 0;
         g_hm_af_con = g_pcfg.console;
         g_hm_af_revision = g_rom_view_revision;
         fe_evt("art_queue console=%d n=%d", g_pcfg.console, n);
      }
   }
   if (!g_hm_af_generation)
      g_hm_af_retry_polls = 60;
   free(paths);
   free(pp);
   free(np);
}

static void hm_art_focus(const char *rom_dir, int rom, int idle)
{
   char path[PSP_FILE_PATH_CAP * 2];
   if (idle < IDLE_SELECTED || !g_hm_af_generation ||
       rom < 0 || rom >= g_hm_af_n || rom == g_hm_af_focus)
      return;
   if (psp_rom_path_join(path, sizeof(path), rom_dir, g_roms[rom].name) != 0)
      return;
   artfetch_focus(g_hm_af_generation, path, g_roms[rom].base);
   g_hm_af_focus = rom;
}

static int hm_art_matches(int rom, const char *base, int count)
{
   return rom >= 0 && rom < count && g_roms[rom].base &&
          !strcmp(g_roms[rom].base, base);
}

/* A picture came for `base` (NULL: all cached games after coalesced arrivals).
 * Art made without it -- "none", tile, cover-as-hero -- is made again. */
static void hm_art_arrived(const char *base, int n)
{
   int i, count = n;
   /* Only artwork keys are marked: save metadata and shelf shots keep their
    * epoch, and the loader's current batch is not cancelled (hm_art_apply).
    * Visible textures stay until their replacement is adopted. */
   if (!base)
   {
      /* Coalesced: every raw key, whatever count the caller had (a hidden
       * Starred or Find row can own a cached "none" tile). */
      g_hm_art_all = g_hm_art_any = 1;
      for (i = 0; i < ART_SLOTS; i++)
         g_art[i].state = 0;
      g_hero_state = 0;
      return;
   }
   /* Cache ownership is raw-ROM based, including games hidden by Find. */
   for (i = 0; i < n && i < BROWSER_MAX; i++)
      if (hm_art_matches(i, base, count))
         g_hm_art_dirty[i] = 1, g_hm_art_any = 1;
   for (i = 0; i < ART_SLOTS; i++)
      if (g_art[i].state && hm_art_matches(g_art[i].rom_idx, base, count))
         g_art[i].state = 0;
   if (hm_art_matches(g_hero_idx, base, count))
      g_hero_state = 0;
}

static void hm_art_poll(const char *rom_dir, int n, int idle)
{
   char name[256], line[200];
   ui_host_home_idle(idle);          /* the update check (update_check.h) */
   hm_art_hand_over(rom_dir, n);
   /* Keep visible textures until navigation settles. The worker's bounded
    * completion queue coalesces overflow and never waits for the UI. */
   if (idle >= IDLE_SELECTED)
   {
      while (artfetch_take(name, sizeof(name)))
         hm_art_arrived(name, n);
      if (artfetch_resync())
      {
         hm_art_arrived(NULL, n);
         fe_evt("art_resync console=%d n=%d", g_pcfg.console, n);
      }
   }
   while (artfetch_log(line, sizeof(line)))
      fe_evt("%s", line);
}

/* Paths are copied into requests. Neither the inventory pool nor a UI/GPU
 * object is ever referenced by the local I/O thread. */
static int hm_job(const char *rom_dir, int rom, menu_load_job *j)
{
   extern char g_dir_base[];
   size_t stem = ui_rom_stem_length(g_roms[rom].base);
   memset(j, 0, sizeof(*j));
   if (stem >= sizeof(j->stem) || strlen(g_dir_base) >= sizeof(j->root) ||
       psp_rom_path_join(j->rom, sizeof(j->rom), rom_dir, g_roms[rom].name) ||
       browser_rom_state_path(rom_dir, rom, 1, j->state1, sizeof(j->state1)))
      return 0;
   memcpy(j->stem, g_roms[rom].base, stem);
   strcpy(j->root, g_dir_base);
   j->console = g_pcfg.console;
   j->cart = g_pcfg.ui_carts;
   j->generation = g_hm_generation;
   j->epoch = hm_epoch(rom);
   j->art_epoch = hm_art_epoch(rom);
   return 1;
}
static int hm_result_rom(const char *rom_dir, int n, const menu_load_result *r)
{
   char path[ML_PATH];
   if (r->job.generation != g_hm_generation ||
       r->job.focus != g_hm_load_serial || r->job.console != g_pcfg.console)
      return -1;
   /* Only the batch's own games (at most 1 + ML_NEIGHBORS), not every
    * game in the library: the path joined per candidate was a whole-list
    * snprintf + strcmp scan for each result, on the UI thread. */
   for (unsigned k = 0; k < g_hm_batch_n; k++)
   {
      int i = g_hm_batch_rom[k];
      if (i >= 0 && i < n && i < BROWSER_MAX &&
          r->job.epoch == hm_epoch(i) &&
          ((r->kind != ML_TILE && r->kind != ML_STILL) ||
           r->job.art_epoch == hm_art_epoch(i)) &&
          psp_rom_path_join(path, sizeof(path), rom_dir, g_roms[i].name) == 0 &&
          !strcmp(path, r->job.rom))
         return i;
   }
   return -1;
}
static void hm_adopt_meta(int rom, const menu_load_result *r)
{
   hm_meta *m = &g_hm_meta[rom];
   m->value = r->meta;
   m->status = r->status;
   m->epoch = r->job.epoch;
   m->retry_us = hm_retry(r->status, &m->attempts);
   if (r->status == ML_OK)
   {
      int missing = m->value.battery == ML_MISSING;
      for (int i = 0; i < PSP_STATE_SLOT_COUNT; i++)
         missing |= m->value.state[i] == ML_MISSING;
      if (missing) m->retry_us = plat_time_us() + 30000000u;
   }
   if (m->value.battery != ML_UNKNOWN)
      g_roms[rom].has_sav = m->value.battery == ML_PRESENT;
}
static void hm_adopt_image(int rom, menu_load_result *r)
{
   vs_img *im = NULL;
   int status = r->status;
   if (r->kind == ML_TILE)
   {
      hm_tile *t = hm_tile_find(rom);
      if (status == ML_OK)
      {
         int standard = (int)r->w == HM_TEX && (int)r->h == HM_TEX;
         if (standard && t->img && vs_img_writable(t->img))
         {
            im = t->img;
            vs_img_set(im, r->pixels, (int)r->w);
            g_hm_uploaded = 1;
         }
         else
         {
            im = standard ? hm_tile_pool_take() : NULL;
            if (!im) im = vs_img_new((int)r->w, (int)r->h);
            if (im)
            {
               vs_img_set(im, r->pixels, (int)r->w);
               g_hm_uploaded = 1;
               if (t->img)
               {
                  if (standard) hm_tile_pool_put(t->img);
                  else vs_img_free(t->img);
               }
               t->img = im;
            }
            else status = ML_ERROR;
         }
         if (im)
         {
            hm_halo_make(t, (const uint32_t *)r->pixels, (int)r->w, (int)r->h);
            t->state = 1;
            t->blank = r->job.cart && r->cart_blank;
            t->wanted = r->job.cart && r->cart_wanted;
         }
      }
      if (!im && !t->img) t->state = -1;
      t->epoch = r->job.epoch;
      t->art_epoch = r->job.art_epoch;
      t->retry_us = hm_retry(status, &t->attempts);
      /* art may still come for a bare shell (put there by hand) */
      if (im && t->blank) t->retry_us = plat_time_us() + 30000000u;
      return;
   }
   else if (r->kind == ML_STILL)
   {
      if (status == ML_OK)
      {
         if (g_hm_pic.old && g_hm_pic.old_a <= 0.5f)
         {
            hm_still_spare_put(g_hm_pic.old, g_hm_pic.old_w, g_hm_pic.old_h);
            g_hm_pic.old = NULL;
         }
         im = hm_still_spare_take((int)r->w, (int)r->h);
         if (!im)
         {
            /* Drop mismatched spare first so peak CDRAM stays <= 2 stills. */
            hm_still_spare_drop();
            im = vs_img_new((int)r->w, (int)r->h);
         }
         if (im) { vs_img_set(im, r->pixels, (int)r->w); g_hm_uploaded = 1; }
         else status = ML_ERROR;
      }
      g_hm_still_for = rom;
      g_hm_pic.epoch = r->job.epoch;
      g_hm_pic.art_epoch = r->job.art_epoch;
      g_hm_pic.retry_us = hm_retry(status, &g_hm_pic.attempts);
      if (im)
      {
         if (g_hm_pic.old) vs_img_free(g_hm_pic.old);
         g_hm_pic.old = g_hm_pic.img;
         g_hm_pic.old_rom = g_hm_pic.rom;
         g_hm_pic.old_state = g_hm_pic.state;
         g_hm_pic.old_w = g_hm_pic.w; g_hm_pic.old_h = g_hm_pic.h;
         g_hm_pic.old_a = g_hm_pic.a;
         g_hm_pic.img = im; g_hm_pic.rom = rom;
         g_hm_pic.w = (int)r->w; g_hm_pic.h = (int)r->h;
         g_hm_pic.state = r->source == ML_SOURCE_HERO ? 3 : 1;
         g_hm_pic.a = 0;
         if (g_hm_pic.state == 1)
            hm_blur_make(rom, r->pixels, (int)r->w, (int)r->h, 0);
      }
      return;
   }
   else
   {
      unsigned i = 0;
      while (i < PSP_STATE_SLOT_COUNT && r->kind != ((unsigned)ML_STATE0 << i)) i++;
      if (i >= PSP_STATE_SLOT_COUNT || g_hm_cards.rom != rom)
         return;
      if (status == ML_OK)
      {
         im = vs_img_new((int)r->w, (int)r->h);
         if (im) { vs_img_set(im, r->pixels, (int)r->w); g_hm_uploaded = 1; }
         else status = ML_ERROR;
      }
      if (im)
      {
         if (g_hm_cards.img[i]) vs_img_free(g_hm_cards.img[i]);
         g_hm_cards.img[i] = im;
         g_hm_cards.w[i] = (int)r->w; g_hm_cards.h[i] = (int)r->h;
         g_hm_cards.status[i] = 1;
      }
      else if (!g_hm_cards.img[i]) g_hm_cards.status[i] = 2;
      g_hm_cards.epoch[i] = r->job.epoch;
      g_hm_cards.retry_us[i] = hm_retry(status, &g_hm_cards.attempts[i]);
   }
}
static int hm_image_due(const hm_tile *t, int rom, uint64_t now)
{
   return t->epoch != hm_epoch(rom) || t->art_epoch != hm_art_epoch(rom) ||
          (t->retry_us && now >= t->retry_us);
}
static int hm_still_due(int rom, uint64_t now)
{
   return g_hm_still_for != rom || g_hm_pic.epoch != hm_epoch(rom) ||
          g_hm_pic.art_epoch != hm_art_epoch(rom) ||
          (g_hm_pic.retry_us && now >= g_hm_pic.retry_us);
}
/* Only a result of the batch now outstanding counts toward finishing it
 * (the worker's take already drops older revisions; this does not rely on
 * that). */
static int hm_result_current(const menu_load_result *r)
{
   return r->job.generation == g_hm_generation &&
          r->job.focus == g_hm_load_serial;
}
static unsigned hm_task_count(unsigned tasks)
{
   unsigned n = 0;
   while (tasks) { tasks &= tasks - 1; n++; }
   return n;
}
static void hm_load_pump(const char *rom_dir, int cur, int n, int n_scan, int idle)
{
   menu_load_result r;
   menu_load_job jobs[1 + ML_NEIGHBORS];
   int rom = view_rom(cur);
   unsigned count = 1, total = 0;
   uint64_t now = plat_time_us();
   g_hm_uploaded = 0;
   if (g_hm_carts_made != g_pcfg.ui_carts)
   {
      /* the look changed in Settings: no tile of the other kind stays */
      for (int i = 0; i < HM_TILES; i++)
      {
         hm_tile_drop(&g_hm_tile[i]);
      }
      g_hm_carts_made = g_pcfg.ui_carts;
      g_hm_art_all = g_hm_art_any = 1;
      g_hm_load_dirty = 1;
   }
   if (idle < IDLE_SELECTED || g_hm_load_rom != rom || g_hm_load_dirty ||
       g_hm_load_open != g_browser_state_open)
   {
      if (g_hm_load_active) menu_load_pause();
      g_hm_load_active = 0; g_hm_load_left = 0;
      g_hm_load_rom = rom; g_hm_load_open = g_browser_state_open;
      g_hm_load_dirty = 0;
      if (idle < IDLE_SELECTED)
      {
         artfetch_nav_busy(1);
         return;
      }
   }
   menu_load_resume();
   for (unsigned i = 0; i < 4 && menu_load_take(0, &r); i++)
   {
      unsigned long long began = md_begin();
      int at = hm_result_rom(rom_dir, n_scan, &r);
      if (at >= 0) hm_adopt_meta(at, &r);
      if (hm_result_current(&r) && g_hm_load_left) g_hm_load_left--;
      menu_load_release(r.slot);
      md_end(MD_PUBLISH, began);
   }
   {
      /* At most one actual GPU texture upload per frame so a 160x160 tile
       * never stacks with a 960x544 hero upload inside the same 16.6 ms frame;
       * absent/error results still drain within the 4 ms budget. */
      static unsigned up_max;
      const uint64_t t0 = plat_time_us();
      unsigned ups = 0;
      while (menu_load_take(1, &r))
      {
         unsigned long long began = md_begin();
         int at = hm_result_rom(rom_dir, n_scan, &r);
         if (at >= 0) hm_adopt_image(at, &r);
         if (hm_result_current(&r) && g_hm_load_left) g_hm_load_left--;
         menu_load_release(r.slot);
         md_end(MD_PUBLISH, began);
         ups++;
         if (g_hm_uploaded || plat_time_us() - t0 >= HM_UPLOAD_BUDGET_US)
            break;
      }
      if (ups > up_max)
      {
         up_max = ups;
         fe_evt("home_upload_budget max=%u us=%u budget_us=%u", ups,
                (unsigned)(plat_time_us() - t0), (unsigned)HM_UPLOAD_BUDGET_US);
      }
   }
   if (!g_hm_load_left) g_hm_load_active = 0;
   if (g_hm_load_active) { artfetch_nav_busy(1); return; }
   /* The batch boundary: artwork that arrived meanwhile becomes due now. */
   hm_art_apply();
   if (!hm_job(rom_dir, rom, &jobs[0])) { artfetch_nav_busy(0); return; }
   g_hm_batch_rom[0] = rom;
   const hm_meta *m = hm_metadata(rom);
   if (!m || (m->retry_us && now >= m->retry_us)) jobs[0].tasks |= ML_META;
   hm_tile *t = hm_tile_find(rom);
   if (hm_image_due(t, rom, now)) jobs[0].tasks |= ML_TILE;
   if (hm_still_due(rom, now)) jobs[0].tasks |= ML_STILL;
   if (g_browser_state_open)
   {
      if (g_hm_cards.rom != rom) { hm_cards_drop(); g_hm_cards.rom = rom; }
      for (unsigned i = 0; m && i < PSP_STATE_SLOT_COUNT; i++)
      {
         strcpy(g_hm_cards.when[i], m->value.when[i]);
         if ((m->value.state[i] == ML_PRESENT || m->value.state[i] == ML_OLD_ONLY) &&
             (g_hm_cards.epoch[i] != hm_epoch(rom) ||
              (g_hm_cards.retry_us[i] && now >= g_hm_cards.retry_us[i])))
            jobs[0].tasks |= ML_STATE0 << i;
      }
   }
   /* Only the nearby row is optional, distance-ordered and bounded: the
    * one tile hm_row draws to the left and those to the right that are on
    * screen (it shows up to five), wrapping round a list of more than ten
    * exactly as hm_row does. */
   if (idle >= IDLE_HERO && !g_browser_state_open)
   {
      for (int d = 1; d <= ML_NEIGHBORS && count < 1 + ML_NEIGHBORS; d++)
         for (int side = 0; side < 2 && count < 1 + ML_NEIGHBORS; side++)
         {
            int vi = cur + (side ? -d : d), at;
            if (side && d > 1) continue;
            if (n > 10) vi = ((vi % n) + n) % n;
            else if (vi < 0 || vi >= n) continue;
            at = view_rom(vi);
            if (at == rom) continue;
            t = hm_tile_peek(at);
            if (!t || t->x >= VS_W || !hm_image_due(t, at, now)) continue;
            if (hm_job(rom_dir, at, &jobs[count]))
            {
               g_hm_batch_rom[count] = at;
               jobs[count++].tasks = ML_TILE;
            }
         }
   }
   for (unsigned i = 0; i < count; i++) total += hm_task_count(jobs[i].tasks);
   if (!total) { artfetch_nav_busy(0); return; }
   if (++g_hm_load_serial == 0) ++g_hm_load_serial;
   for (unsigned i = 0; i < count; i++) jobs[i].focus = g_hm_load_serial;
   if (menu_load_submit(jobs, count))
   { g_hm_load_active = 1; g_hm_load_left = total; g_hm_batch_n = count; }
   else
      g_hm_batch_n = 0;
   artfetch_nav_busy(g_hm_load_active);
}

/* Settings and cheats cover Home.  Entering parks the loader without
 * waiting for it (a read in progress is abandoned on its own thread, its
 * result discarded) and forgets the outstanding batch, so nothing is read or
 * published for a page that is not shown.  Leaving changes nothing at once:
 * the next settled Home frame resumes the worker with a fresh batch.  After
 * Settings every artwork key is marked (covers can be looked for again
 * there); saves are not touched by either page. */
static void home_modal_enter(void)
{
   menu_load_pause();
   artfetch_nav_busy(0);
   hm_still_spare_drop();
   hm_tile_pool_clear();
   g_hm_load_active = 0;
   g_hm_load_left = 0;
   g_hm_load_dirty = 1;
}
static void home_modal_leave(int artwork_may_change)
{
   if (artwork_may_change)
      g_hm_art_all = g_hm_art_any = 1;
   g_hm_load_active = 0;
   g_hm_load_left = 0;
   g_hm_load_dirty = 1;
}

/* ---- cartridge pictures from ScreenScraper ------------------------------
 * With the player's own ScreenScraper account signed in, the game the
 * "Cartridges" view rests on is asked about once, quietly (ss_cart).  The
 * answer is a picture or a note that there is none, both kept on the card. */

#define HM_CART_REST_US 1500000u

static char g_hm_cart_asked[PSP_FILE_PATH_CAP];
static int g_hm_cart_rom = -1, g_hm_cart_rest_rom = -1;
static uint64_t g_hm_cart_since, g_hm_cart_wait;

/* The job's stem, as hm_job makes it. */
static void hm_cart_stem(int rom, char *out, size_t cap)
{
   size_t n = ui_rom_stem_length(g_roms[rom].base);
   snprintf(out, cap, "%.*s", (int)n, g_roms[rom].base);
}

static void hm_cart_fetch(const char *rom_dir, int rom)
{
   extern char g_dir_base[];
   char path[PSP_FILE_PATH_CAP], stem[256], user[48];
   uint64_t now = plat_time_us();
   hm_tile *t;
   if (rom != g_hm_cart_rest_rom)
   {
      g_hm_cart_rest_rom = rom;
      g_hm_cart_since = now;
      return;
   }
   if (!g_pcfg.ui_carts || g_browser_state_open || g_shelf_del ||
       now - g_hm_cart_since < HM_CART_REST_US || now < g_hm_cart_wait ||
       ss_busy())
      return;
   t = hm_tile_peek(rom);
   if (!t || t->state != 1 || !t->wanted || !ss_configured() ||
       !ss_login_name(user, sizeof(user)) ||
       psp_rom_path_join(path, sizeof(path), rom_dir, g_roms[rom].name) ||
       !strcmp(path, g_hm_cart_asked))
      return;
   t->wanted = 0;
   if (ss_cart(g_dir_base, path, g_roms[rom].base, g_pcfg.console) != 0)
      return;
   hm_cart_stem(rom, stem, sizeof(stem));
   ss_cart_name(stem);
   snprintf(g_hm_cart_asked, sizeof(g_hm_cart_asked), "%s", path);
   g_hm_cart_rom = rom;
}

/* A quiet job ended (`r` = SS_DONE or SS_FAILED). */
static void hm_cart_done(int r)
{
   g_hm_desc_for = -1;                    /* a description may have come */
   if (r == SS_DONE && ss_cart_file()[0])
   {
      menu_files_art_added(ss_cart_file());
      if (g_hm_cart_rom >= 0 && g_hm_cart_rom < BROWSER_MAX)
         g_hm_art_dirty[g_hm_cart_rom] = 1, g_hm_art_any = 1;
   }
   else if (!ss_answered())
      /* no network: not before five minutes; refused: not this time */
      g_hm_cart_wait = ss_refused() ? ~0ull : plat_time_us() + 300000000u;
   fe_evt("ss_cart result=%d answered=%d %s", r, ss_answered(), ss_detail());
   g_hm_cart_rom = -1;
}

/* ---- the whole page ---------------------------------------------------- */

static float g_hm_lift;               /* 0 = the row, 1 = the states        */

static void shell_home(const char *rom_dir, int cur, int n, int n_scan,
                       int idle)
{
   int rom = view_rom(cur);
   float dy;

   hm_selection_tick(rom);
   hm_art_poll(rom_dir, n_scan, idle);
   hm_art_focus(rom_dir, rom, idle);
   hm_load_pump(rom_dir, cur, n, n_scan, idle);
   if (n > 0)
      hm_cart_fetch(rom_dir, rom);
   g_thm = &THM_DARK;
   g_hm_frame++;
   hm_ease(&g_hm_lift, g_browser_state_open ? 1.0f : 0.0f, 0.22f);
   dy = -HM_LIFT * g_hm_lift;
   if (g_browser_state_open && g_hm_lift > 0.99f)
      dy = -HM_LIFT;

   /* the picture: loaded when the row has settled on a game */
   if (g_hm_pic.rom == rom && g_hm_pic.state > 0)
      hm_ease(&g_hm_pic.a, 255.0f, 0.18f);
   if (g_hm_pic.old)
   {
      hm_ease(&g_hm_pic.old_a, 0.0f, 0.2f);
      if (g_hm_pic.old_a <= 0.5f)
      {
         hm_still_spare_put(g_hm_pic.old, g_hm_pic.old_w, g_hm_pic.old_h);
         g_hm_pic.old = NULL;
      }
   }

   hm_clip_tick(rom, idle);
   hm_backdrop(rom, dy);
   hm_topbar(dy, n_scan);
   hm_row(rom_dir, cur, n, dy, idle);
   hm_focus(rom_dir, rom, dy, idle);
   hm_cards(rom_dir, rom, dy, g_hm_lift);

   /* the pad's hints */
   if (g_shelf_del)
   {
      char q[40];
      static const int ic[2] = { VS_I_BTN_X, VS_I_BTN_O };
      const char *const w[2] = { tr("home.delete"), tr("home.keep") };
      snprintf(q, sizeof(q), tr("home.delete_the_state_in_slot"), g_shelf_del);
      vs_rrect(HM_X - 14, VS_H - 74, VS_W - 2 * HM_X + 28, 56, 28,
               VS_HEX(0x1A2340, 245));
      vs_text(VS_LABEL, HM_X + 8, VS_H - 61, q, HC_TEXT);
      hm_hints(VS_W - HM_X, VS_H - 58, ic, w, 2);
      tch_modal(0);
      UI_TCH_BTN(PSP_CTRL_CROSS, 300, 238, 70, 30);
      UI_TCH_BTN(PSP_CTRL_CIRCLE, 380, 238, 80, 30);
   }
   else if (g_browser_state_open)
   {
      static const int ic_all[3] = { VS_I_BTN_X, VS_I_BTN_SQ, VS_I_BTN_O };
      const char *const w_all[3] = { tr("home.load"), tr("home.delete"), tr("home.back") };
      static const int ic_back[1] = { VS_I_BTN_O };
      const char *const w_back[1] = { tr("home.back") };
      int have = g_browser_state_exists[g_browser_state_slot - 1];
      const int *ic = have ? ic_all : ic_back;
      const char *const *w = have ? w_all : w_back;
      hm_hints(VS_W - HM_X, VS_H - 44, ic, w, have ? 3 : 1);
      if (g_shelf_note[0])
         vs_text(VS_CAPTION, HM_X, VS_H - 44, g_shelf_note, HC_TEXT2);
   }
   else
   {
      /* ONE hint line, the same on every console, at its own y under the
       * buttons (it used to share the buttons' row and vanish whenever a
       * returning player's five buttons filled it). */
      hm_home_hints();
   }
   (void)n_scan;
}

/* A console with no games, or no starred ones: what is missing and the
 * one thing to do about it, in the home screen's own look. */
static void home_empty(const char *rom_dir, int n_scan)
{
   const ui_skin *sk = skin_of(g_pcfg.console);
   char msg[96], dir[PSP_FILE_PATH_CAP];
   float y = 150;
   int con = g_pcfg.console;
   hm_selection_tick(-1);
   g_thm = &THM_DARK;
   vs_rect(0, 0, VS_W, VS_H, HC_BG);
   vs_shadow(330, 120, 300, 220, 110, 160, hm_tint(con, 60));
   hm_topbar(0, n_scan);
   vs_circle(VS_W * 0.5f, y + 20, 56, HC_GLASS);
   if (g_find[0])
   {
      char query[96];
      vs_icon(VS_I_SEARCH, VS_W * 0.5f, y + 36, 56, HC_TEXT3);
      vs_text_c(VS_SUB, VS_W * 0.5f, y + 94, tr("home.no_games_match"), HC_TEXT);
      int elsewhere = g_browser_favs || g_browser_recent
                    ? browser_find_count_all(n_scan) : 0;
      snprintf(query, sizeof(query), "\"%s\"", g_find);
      vs_text_fit(VS_BODY, query, 760);
      vs_text_c(VS_BODY, VS_W * 0.5f, y + 136, query, HC_TEXT2);
      if (elsewhere > 0)
      {
         /* Nothing starred matches, but games do: one press shows them
          * (SELECT keeps the search). */
         float w1 = vs_text_w(VS_LABEL, tr("home.clear")) + 76;
         float w2 = vs_text_w(VS_LABEL, tr("home.all_games")) + 76, x;
         snprintf(msg, sizeof(msg), elsewhere == 1
                  ? tr("home.1_game_matches_in_all_games")
                  : tr("home.games_match_in_all_games"), elsewhere);
         vs_text_c(VS_CAPTION, VS_W * 0.5f, y + 174, msg, HC_TEXT2);
         x = VS_W * 0.5f - (w1 + 14 + w2) * 0.5f;
         x = hm_button(x, y + 216, VS_I_BACK, tr("home.clear"), 0, PSP_CTRL_CIRCLE);
         /* (not SELECT: with more views than two, it is not the way back) */
         hm_button(x, y + 216, VS_I_GRID, tr("home.all_games"), 1,
                   BROWSER_TAB_BUTTON(0));
      }
      else
      {
         vs_text_c(VS_CAPTION, VS_W * 0.5f, y + 174,
                   tr("home.try_fewer_words_or_part_of"), HC_TEXT3);
         hm_button(VS_W * 0.5f - 90, y + 216, VS_I_BACK, tr("home.clear"), 1,
                   PSP_CTRL_CIRCLE);
      }
      return;
   }
   else if (g_browser_recent)
   {
      vs_icon(VS_I_REWIND, VS_W * 0.5f, y + 20, 56, hm_tint(con, 255));
      snprintf(msg, sizeof(msg), tr("home.no_games_played_yet"), sk->id);
      vs_text_c(VS_TITLE, VS_W * 0.5f, y + 96, msg, HC_TEXT);
      vs_text_c(VS_BODY, VS_W * 0.5f, y + 156,
                tr("home.the_games_you_play_show_up"), HC_TEXT2);
      hm_button(VS_W * 0.5f - 110, y + 216, VS_I_GRID, tr("home.all_games"), 1,
                BROWSER_TAB_BUTTON(0));
      return;
   }
   else if (g_browser_favs && g_view_kind > VK_STAR)
   {
      /* Most played, Not played yet, a collection, a playlist: nothing of it
       * on this console */
      vs_icon(g_view_kind == VK_MOST ? VS_I_REWIND : VS_I_FOLDER, VS_W * 0.5f,
              y + 20, 56, hm_tint(con, 255));
      if (g_view_kind == VK_COLL || g_view_kind == VK_LPL)
         snprintf(msg, sizeof(msg), tr("home.nothing_of_on"), lib_view_name(g_view_kind, g_view_which), sk->id);
      else
         snprintf(msg, sizeof(msg), g_view_kind == VK_MOST
                  ? tr("home.no_games_played_yet") : tr("home.every_game_has_been_played"),
                  sk->id);
      vs_text_fit(VS_TITLE, msg, 800);
      vs_text_c(VS_TITLE, VS_W * 0.5f, y + 96, msg, HC_TEXT);
      vs_text_c(VS_BODY, VS_W * 0.5f, y + 156,
                g_view_kind == VK_COLL ? tr("home.press_select_and_square_on_a")
                : g_view_kind == VK_LPL ? tr("home.a_retroarch_playlist_it_lists_games")
                : g_view_kind == VK_MOST ? tr("home.the_games_you_play_show_up_2")
                : tr("home.the_games_you_have_not_started"), HC_TEXT2);
      hm_button(VS_W * 0.5f - 110, y + 216, VS_I_GRID, tr("home.all_games"), 1,
                BROWSER_TAB_BUTTON(0));
      return;
   }
   else if (g_browser_favs)
   {
      vs_icon(VS_I_STAR_O, VS_W * 0.5f, y + 20, 56, hm_tint(con, 255));
      snprintf(msg, sizeof(msg), tr("home.no_starred_games_yet"), sk->id);
      vs_text_c(VS_TITLE, VS_W * 0.5f, y + 96, msg, HC_TEXT);
      vs_text_c(VS_BODY, VS_W * 0.5f, y + 156,
                tr("home.press_square_on_a_game_to"), HC_TEXT2);
      hm_button(VS_W * 0.5f - 110, y + 216, VS_I_GRID, tr("home.all_games"), 1,
                BROWSER_TAB_BUTTON(0));
      return;
   }
   {
      int others = vita_browser_others(rom_dir);
      vs_icon(VS_I_CART, VS_W * 0.5f, y + 20, 60, hm_tint(con, 255));
      snprintf(msg, sizeof(msg), tr("home.no_games_yet"), sk->full);
      vs_text_c(VS_TITLE, VS_W * 0.5f, y + 96, msg, HC_TEXT);
      snprintf(msg, sizeof(msg), tr("home.copy_your_files_into_this_folder")
, sk->ext);
      vs_text_c(VS_BODY, VS_W * 0.5f, y + 154, msg, HC_TEXT2);
      snprintf(dir, sizeof(dir), "%s", rom_dir);
      vs_text_fit(VS_LABEL, dir, 760);
      {
         float w = vs_text_w(VS_LABEL, dir) + 40;
         vs_rrect(VS_W * 0.5f - w * 0.5f, y + 192, w, 44, 22, HC_GLASS);
         vs_text_c(VS_LABEL, VS_W * 0.5f, y + 202, dir, HC_TEXT);
      }
      if (others > 0)
      {
         /* the button opens the console picker, which lists the counts */
         snprintf(msg, sizeof(msg), tr("home.choose_another_console"));
         {
            float w = vs_text_w(VS_LABEL, msg) + 76;
            hm_button(VS_W * 0.5f - w * 0.5f, y + 262, VS_I_BTN_TRI, msg, 1,
                      PSP_CTRL_TRIANGLE);
         }
      }
      else
      {
         float w = vs_text_w(VS_LABEL, tr("home.look_again")) + 76;
         hm_button(VS_W * 0.5f - w * 0.5f, y + 262, VS_I_REFRESH,
                   tr("home.look_again"), 1, PSP_CTRL_CROSS);
      }
      if (vita_extra_note(dir, sizeof(dir))[0])
      {
         vs_text_fit(VS_CAPTION, dir, 760);
         vs_text_c(VS_CAPTION, VS_W * 0.5f, y + 330, dir, HC_TEXT2);
      }
   }
}

/* The picker's share of the pad and the finger, before home_remap turns the
 * directions sideways.  Closed: L / R open it one console back / on, a tap on
 * the pill opens it on the console in use (TRIANGLE is ScreenScraper's).
 * Open: R / DOWN step on, L / UP step back (wrapping), a tap on a row picks it and closes,
 * CIRCLE cancels (closes and shows the console that was in use when the list
 * opened again), and any other button, or a tap beside the list, closes it,
 * keeps the console the highlight is on and is spent on that.  Every step
 * shows its console at once; the list closing by itself 1.2 s after the last
 * step keeps it.  A move asks the browser for the console (g_con_pick); the
 * switch itself is done where the browser keeps its list. */
static void hm_pick_pad(unsigned *e)
{
   unsigned in = *e;
   int want_open = 0, step = 0, close = 0, row = -1;
   int can = !g_browser_state_open && !g_shelf_del && !g_ret_on &&
             !g_swap.active && !g_pop.active && g_hm_lift <= 0.02f &&
             hm_con_n() > 1;

   if (!g_pick_on)
   {
      if (!can)
         return;
      int lr = (in & PSP_CTRL_RTRIGGER) ? 1 : (in & PSP_CTRL_LTRIGGER) ? -1 : 0;
      if (lr)
         want_open = 1;           /* L / R: the previous / next console */
      if (in & BROWSER_CON_BUTTON)
      {
         /* only the pill is a region of this button while closed */
         want_open = 1;
         tch_reset();
      }
      *e = in & ~(PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER | BROWSER_CON_BUTTON);
      if (want_open)
      {
         g_pick_on = 1;
         g_pick_sel = hm_con_row(g_pcfg.console);
         g_pick_open_con = g_pcfg.console;
         g_pick_idle = 0;
         g_pick_snap = 1;
         g_pick_drag = 0.0f;
         g_pick_touch = (in & BROWSER_CON_BUTTON) != 0;
         fe_evt("ui_picker open console=%d", g_pcfg.console);
         if (lr)
         {
            g_pick_sel = (g_pick_sel + hm_con_n() + lr) % hm_con_n();
            if (hm_con_at(g_pick_sel) != g_pcfg.console)
               g_con_pick = hm_con_at(g_pick_sel);
            g_pick_touch = 0;
         }
      }
      return;
   }

   /* open */
   g_pick_idle++;
   /* the finger: a drag that began on a row scrolls the list (a list longer
    * than the panel has rows no tap could reach otherwise), and the list
    * does not close under a finger that is down */
   if (g_tch.down && !g_tch.dead)
   {
      g_pick_idle = 0;
      if (g_tch.moved && g_tch.axis == 2 && g_tch.land >= 0 &&
          g_tch.land_r.btn == BROWSER_CON_BUTTON && g_tch.land_r.id >= 1)
         g_pick_drag -= g_tch.dy * 2.0f / HM_PICK_ROW;
   }
   if (in & BROWSER_CON_BUTTON)
   {
      if (g_tch.land_r.id >= 1 && g_tch.land_r.id <= hm_con_n())
         row = g_tch.land_r.id - 1;
      else
         close = 1;
      in &= ~BROWSER_CON_BUTTON;
   }
   if (row >= 0)
   {
      g_pick_sel = row;
      step = 2;
      close = 1;
      in = 0;
   }
   else if (in & (PSP_CTRL_RTRIGGER | PSP_CTRL_DOWN))
   {
      g_pick_sel = (g_pick_sel + 1) % hm_con_n();
      step = 1;
      in = 0;
   }
   else if (in & (PSP_CTRL_LTRIGGER | PSP_CTRL_UP))
   {
      g_pick_sel = (g_pick_sel + hm_con_n() - 1) % hm_con_n();
      step = 1;
      in = 0;
   }
   else if (in & PSP_CTRL_CIRCLE)
   {
      /* cancel: back to the console that was in use when the list opened */
      g_pick_sel = hm_con_row(g_pick_open_con);
      g_con_pick = g_pick_open_con;
      fe_evt("ui_picker cancel console=%d", g_pick_open_con);
      close = 1;
   }
   else if (in)
      close = 1;
   if (step)
   {
      g_pick_idle = 0;
      g_pick_drag = 0.0f;
      if (step == 1)
         g_pick_touch = 0;          /* the pad has it: its 1.2 s rule again */
      if (hm_con_at(g_pick_sel) != g_pcfg.console)
         g_con_pick = hm_con_at(g_pick_sel);
      fe_evt("ui_picker move row=%d console=%d", g_pick_sel,
             hm_con_at(g_pick_sel));
   }
   if (g_pick_idle >= HM_PICK_HOLD && !g_pick_touch)
      close = 1;
   if (close)
   {
      g_pick_on = 0;
      fe_evt("ui_picker close console=%d idle=%d", hm_con_at(g_pick_sel),
             g_pick_idle);
      tch_reset();
   }
   *e = 0;
}

/* The browser's directions, for a row that runs sideways (see the top). */
static unsigned home_remap(unsigned e)
{
   unsigned out = e & ~(unsigned)(PSP_CTRL_UP | PSP_CTRL_DOWN | PSP_CTRL_LEFT |
                                  PSP_CTRL_RIGHT);
   if (g_browser_state_open)
   {
      if (e & PSP_CTRL_LEFT)  out |= PSP_CTRL_UP;
      if (e & PSP_CTRL_RIGHT) out |= PSP_CTRL_DOWN;
      if (e & PSP_CTRL_UP)    out |= PSP_CTRL_CIRCLE;
   }
   else
   {
      if (e & PSP_CTRL_LEFT)  out |= PSP_CTRL_UP;
      if (e & PSP_CTRL_RIGHT) out |= PSP_CTRL_DOWN;
      if (e & PSP_CTRL_DOWN)  out |= PSP_CTRL_LEFT;
      if (e & PSP_CTRL_UP)    out |= BROWSER_FRESH_BUTTON;  /* Start over */
   }
   return out;
}

static void home_free(void)
{
   int i;
   /* a game may be starting: nobody would take a quiet job's answer */
   ss_drop_quiet();
   g_hm_cart_rom = g_hm_cart_rest_rom = -1;
   menu_load_pause();
   artfetch_nav_busy(0);
   if (++g_hm_generation == 0) ++g_hm_generation;
   memset(g_hm_meta, 0, sizeof(g_hm_meta));
   memset(g_hm_epoch, 0, sizeof(g_hm_epoch));
   memset(g_hm_art_epoch, 0, sizeof(g_hm_art_epoch));
   memset(g_hm_art_dirty, 0, sizeof(g_hm_art_dirty));
   g_hm_art_any = g_hm_art_all = 0;
   g_hm_load_rom = g_hm_load_open = g_hm_still_for = -1;
   g_hm_load_active = 0; g_hm_load_left = g_hm_load_dirty = 0;
   for (i = 0; i < HM_TILES; i++)
   {
      hm_tile_drop(&g_hm_tile[i]);
   }
   hm_tile_pool_clear();
   hm_still_spare_drop();
   if (g_hm_pic.img)
      vs_img_free(g_hm_pic.img);
   if (g_hm_pic.old)
      vs_img_free(g_hm_pic.old);
   memset(&g_hm_pic, 0, sizeof(g_hm_pic));
   g_hm_pic.rom = -1;
   hm_cards_drop();
   hm_clip_drop();
   g_hm_states_for = -1;
   g_hm_blurb_for = -1;
   g_hm_blurb[0] = '\0';
   g_hm_label_for = -1;
   free(g_hm_buf);
   g_hm_buf = NULL;
   free(g_hm_sq);
   g_hm_sq = NULL;
}

/* The browser opens: nothing is cached from the last visit (the list may
 * have changed, a game was played: its scene is new). */
static void home_reset(void)
{
   home_free();
   (void)menu_load_start(menu_files_load);
   menu_load_resume();
   g_hm_clip.none_for = -1;
   g_hm_lift = 0.0f;
}

#endif /* UI_VITA_HOME_H */
