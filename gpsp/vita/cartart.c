/* cartart.c -- see cartart.h. */
#include "cartart.h"

#include <ctype.h>
#include <math.h>
#include <stddef.h>
#include <string.h>

#define CART_N ((int)(sizeof(CART_SHELLS) / sizeof(CART_SHELLS[0])))

const cart_shell *cartart_shell(int console)
{
   return console >= 0 && console < CART_N ? &CART_SHELLS[console] : NULL;
}

/* ---- regions ------------------------------------------------------------ */

static int word_is(const char *a, size_t n, const char *b)
{
   size_t i;
   if (strlen(b) != n)
      return 0;
   for (i = 0; i < n; i++)
      if (tolower((unsigned char)a[i]) != b[i])
         return 0;
   return 1;
}

static int word_region(const char *w, size_t n)
{
   static const struct { const char *word; int region; } T[] = {
      { "usa", CART_REG_USA }, { "u", CART_REG_USA }, { "ue", CART_REG_USA },
      { "europe", CART_REG_EUR }, { "e", CART_REG_EUR },
      { "germany", CART_REG_EUR }, { "france", CART_REG_EUR },
      { "spain", CART_REG_EUR }, { "italy", CART_REG_EUR },
      { "uk", CART_REG_EUR }, { "netherlands", CART_REG_EUR },
      { "sweden", CART_REG_EUR }, { "australia", CART_REG_EUR },
      { "japan", CART_REG_JPN }, { "j", CART_REG_JPN },
      { "ju", CART_REG_JPN },
      { "world", CART_REG_WORLD }, { "w", CART_REG_WORLD },
      { "jue", CART_REG_WORLD },
   };
   size_t i;
   for (i = 0; i < sizeof(T) / sizeof(T[0]); i++)
      if (word_is(w, n, T[i].word))
         return T[i].region;
   return CART_REG_NONE;
}

int cartart_region(const char *name)
{
   const char *p = name;
   /* the first word of a (...) group that names a region */
   while (p && (p = strchr(p, '(')) != NULL)
   {
      for (p++; *p && *p != ')';)
      {
         const char *start, *end;
         int r;
         while (*p == ' ' || *p == ',')
            p++;
         start = p;
         while (*p && *p != ',' && *p != ')')
            p++;
         for (end = p; end > start && end[-1] == ' '; end--)
            ;
         r = word_region(start, (size_t)(end - start));
         if (r != CART_REG_NONE)
            return r;
      }
   }
   return CART_REG_NONE;
}

const char *const *cartart_ss_regions(int region)
{
   static const char *const ORDER[][6] = {
      { "wor", "us", "eu", "ss", "jp", NULL },     /* none  */
      { "us", "wor", "ss", "eu", "jp", NULL },     /* USA   */
      { "eu", "wor", "ss", "us", "jp", NULL },     /* EUR   */
      { "jp", "wor", "ss", "us", "eu", NULL },     /* JPN   */
      { "wor", "us", "eu", "ss", "jp", NULL },     /* World */
   };
   if (region < CART_REG_NONE || region > CART_REG_WORLD)
      region = CART_REG_NONE;
   return ORDER[region];
}

/* ---- pixels ------------------------------------------------------------- */

/* The average of src's pixels under the box [x0,x1) x [y0,y1), colour
 * weighted by alpha so that transparent edges leave no dark fringe. */
static uint32_t sample(const uint32_t *src, int sw, int sh, float x0,
                       float y0, float x1, float y1)
{
   int ax = (int)x0, ay = (int)y0, bx = (int)ceilf(x1), by = (int)ceilf(y1);
   unsigned r = 0, g = 0, b = 0, a = 0, n = 0;
   int x, y;
   if (ax < 0) ax = 0;
   if (ay < 0) ay = 0;
   if (bx > sw) bx = sw;
   if (by > sh) by = sh;
   if (bx <= ax) bx = ax + 1;
   if (by <= ay) by = ay + 1;
   if (ax >= sw) ax = sw - 1, bx = sw;
   if (ay >= sh) ay = sh - 1, by = sh;
   for (y = ay; y < by; y++)
      for (x = ax; x < bx; x++)
      {
         uint32_t c = src[(size_t)y * sw + x];
         unsigned ca = c >> 24;
         r += (c & 255) * ca;
         g += ((c >> 8) & 255) * ca;
         b += ((c >> 16) & 255) * ca;
         a += ca;
         n++;
      }
   if (!a)
      return 0;
   return (uint32_t)(a / n) << 24 | (b / a) << 16 | (g / a) << 8 | r / a;
}

/* a over b's colour by `cover` (0..1); b's alpha stays */
static uint32_t mix(uint32_t under, uint32_t over, float cover)
{
   unsigned k = cover <= 0 ? 0 : cover >= 1 ? 256 : (unsigned)(cover * 256);
   unsigned r = ((under & 255) * (256 - k) + (over & 255) * k) >> 8;
   unsigned g = (((under >> 8) & 255) * (256 - k) + ((over >> 8) & 255) * k) >> 8;
   unsigned b = (((under >> 16) & 255) * (256 - k) + ((over >> 16) & 255) * k) >> 8;
   return (under & 0xff000000u) | b << 16 | g << 8 | r;
}

/* the printed label's soft diagonal reflection at (u, v), each 0..1 */
static float gloss(float u, float v)
{
   float d = (u + v * 0.6f - 0.45f) / 0.18f;
   float t = 1.0f - d * d;
   return t > 0 ? t * t * 0.16f : 0.0f;
}

static void disc_label(uint32_t *tile, const cart_shell *s,
                       const uint32_t *art, int aw, int ah)
{
   const float mid = CART_EDGE * 0.5f, k = CART_EDGE / 176.0f;
   const float outer = 80.0f * k, inner = 19.0f * k;
   const float side = (float)(aw < ah ? aw : ah);
   const float ox = (aw - side) * 0.5f, oy = (ah - side) * 0.5f;
   const float step = side / (float)s->w;
   int x, y;
   for (y = s->y; y < s->y + s->h; y++)
      for (x = s->x; x < s->x + s->w; x++)
      {
         float dx = x + 0.5f - mid, dy = y + 0.5f - mid;
         float d = sqrtf(dx * dx + dy * dy);
         float cover = outer - d < d - inner ? outer - d : d - inner;
         float px = ox + (x - s->x) * step, py = oy + (y - s->y) * step;
         uint32_t c;
         if (cover <= 0)
            continue;
         c = sample(art, aw, ah, px, py, px + step, py + step);
         if (cover > 1.0f)
            cover = 1.0f;
         cover *= (c >> 24) / 255.0f;      /* a round label's own cut-outs */
         c = mix(c | 0xff000000u, 0xffffffffu,
                 gloss((float)x / CART_EDGE, (float)y / CART_EDGE));
         tile[y * CART_EDGE + x] = mix(tile[y * CART_EDGE + x], c, cover);
      }
}

/* The part of `art` that is not transparent: a scan's margins are not part
 * of the sticker.  Leaves the whole picture if nothing in it is opaque. */
static void opaque_box(const uint32_t *art, int aw, int ah, int *x0, int *y0,
                       int *w, int *h)
{
   int l = aw, t = ah, r = -1, b = -1, x, y;
   for (y = 0; y < ah; y++)
      for (x = 0; x < aw; x++)
         if ((art[(size_t)y * aw + x] >> 24) >= 128)
         {
            if (x < l) l = x;
            if (x > r) r = x;
            if (y < t) t = y;
            if (y > b) b = y;
         }
   if (r < l || b < t)
      l = 0, t = 0, r = aw - 1, b = ah - 1;
   *x0 = l; *y0 = t; *w = r - l + 1; *h = b - t + 1;
}

void cartart_label(uint32_t *tile, int console, const uint32_t *art,
                   int aw, int ah)
{
   const cart_shell *s = cartart_shell(console);
   float fx, fy, scale, ox, oy, r;
   int bx0, by0, bw, bh, x, y;
   if (!s || !art || aw <= 0 || ah <= 0)
      return;
   if (s->disc)
   {
      disc_label(tile, s, art, aw, ah);
      return;
   }
   opaque_box(art, aw, ah, &bx0, &by0, &bw, &bh);
   /* A sticker of nearly the shell's shape covers it, a sliver of its border
    * cut off.  One of another shape is shown whole, so that no lettering is
    * lost, and its border colours are drawn out to the shell's edges. */
   fx = (float)s->lw / bw;
   fy = (float)s->lh / bh;
   scale = fmaxf(fx, fy) <= fminf(fx, fy) * 1.2f ? fmaxf(fx, fy)
                                                 : fminf(fx, fy);
   ox = bx0 + (bw - s->lw / scale) * 0.5f;
   oy = by0 + (bh - s->lh / scale) * 0.5f;
   r = (float)s->lr;
   for (y = 0; y < s->lh; y++)
      for (x = 0; x < s->lw; x++)
      {
         float ax = ox + x / scale, ay = oy + y / scale;
         /* how far the pixel's middle is from the rounded rectangle's core */
         float dx = fmaxf(fmaxf(r - (x + 0.5f), (x + 0.5f) - (s->lw - r)), 0.0f);
         float dy = fmaxf(fmaxf(r - (y + 0.5f), (y + 0.5f) - (s->lh - r)), 0.0f);
         float cover = r + 0.5f - sqrtf(dx * dx + dy * dy);
         uint32_t *p = &tile[(s->ly + y) * CART_EDGE + s->lx + x];
         uint32_t c;
         if (cover <= 0)
            continue;
         /* outside the picture: its nearest pixels */
         ax = fminf(fmaxf(ax, (float)bx0), bx0 + bw - 1 / scale);
         ay = fminf(fmaxf(ay, (float)by0), by0 + bh - 1 / scale);
         c = sample(art, aw, ah, ax, ay, ax + 1 / scale, ay + 1 / scale);
         c = mix(0xff1e2130u, c | 0xff000000u, (c >> 24) / 255.0f);
         c = mix(c, 0xffffffffu, gloss((float)x / s->lw, (float)y / s->lh));
         *p = mix(*p, c, cover);
      }
}

void cartart_tag(uint32_t *tile, int console, int region)
{
   const cart_shell *s = cartart_shell(console);
   const unsigned char *bits;
   int w, x, y, x0, y0;
   if (!s)
      return;
   if (region == CART_REG_USA)
      bits = CART_TAG_USA, w = CART_TAG_USA_W;
   else if (region == CART_REG_EUR)
      bits = CART_TAG_EUR, w = CART_TAG_EUR_W;
   else if (region == CART_REG_JPN)
      bits = CART_TAG_JPN, w = CART_TAG_JPN_W;
   else
      return;
   x0 = s->tag_x - w;
   y0 = s->tag_y - CART_TAG_H / 2;
   for (y = 0; y < CART_TAG_H; y++)
      for (x = 0; x < w; x++)
      {
         int px = x0 + x, py = y0 + y;
         if (px < 0 || py < 0 || px >= CART_EDGE || py >= CART_EDGE)
            continue;
         /* a disc's tag is light on the picture, a strip's is dark ink */
         tile[py * CART_EDGE + px] =
            mix(tile[py * CART_EDGE + px], s->disc ? 0xffffffffu : 0xff2e2222u,
                bits[y * w + x] / 255.0f);
      }
}

void cartart_contain(const uint32_t *src, int sw, int sh, uint32_t *tile)
{
   float scale, w, h, x0, y0;
   int x, y;
   memset(tile, 0, (size_t)CART_EDGE * CART_EDGE * 4);
   if (!src || sw <= 0 || sh <= 0)
      return;
   scale = fminf((float)CART_EDGE / sw, (float)CART_EDGE / sh);
   w = sw * scale;
   h = sh * scale;
   x0 = (CART_EDGE - w) * 0.5f;
   y0 = (CART_EDGE - h) * 0.5f;
   for (y = 0; y < CART_EDGE; y++)
      for (x = 0; x < CART_EDGE; x++)
      {
         float fx = x + 0.5f - x0, fy = y + 0.5f - y0, sx, sy;
         if (fx < 0 || fy < 0 || fx >= w || fy >= h)
            continue;
         sx = (fx - 0.5f) / scale;
         sy = (fy - 0.5f) / scale;
         tile[y * CART_EDGE + x] =
            sample(src, sw, sh, sx, sy, sx + 1 / scale, sy + 1 / scale);
      }
}
