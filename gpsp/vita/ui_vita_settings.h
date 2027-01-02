/* ui_vita_settings.h -- the Vita's Settings: tabs and drop-down lists.
 *
 * Included into psp/ui_psp.c after set_draw_row().  The rows, their order and
 * what each one does stay in ui_psp.c; this file adds
 *
 *   - one tab per section (L / R, or a tap).  The page lists the rows of the
 *     cursor's section; UP / DOWN past its ends walk into the next one, so the
 *     order of the rows is what it always was.
 *   - a drop-down for a row with three or more values (X).  LEFT / RIGHT on
 *     the row still step through them.
 */
#ifndef UI_VITA_SETTINGS_H
#define UI_VITA_SETTINGS_H

/* ---- tabs ---------------------------------------------------------------- */

#define SET_TABS_MAX 12

static int   g_set_tab_row[SET_COUNT]; /* header -> the row last on, 0 = none */
static int   g_set_tab_last = -1;      /* the tab drawn last                  */
static float g_set_tab_off;            /* the strip's scroll, screen px       */

/* The tabs that have a row to offer, in the page's order. */
static int set_tabs(int tab[SET_TABS_MAX])
{
   int k, j, n = 0;
   for (k = 0; k < (int)sizeof(set_sec_order) && n < SET_TABS_MAX; k++)
   {
      const int h = set_sec_order[k];
      for (j = h + 1; j < SET_COUNT && !set_rows[j].header; j++)
         if (set_row_enabled(j))
         {
            tab[n++] = h;
            break;
         }
   }
   return n;
}

static void set_tab_open(int hdr)
{
   int j = g_set_tab_row[hdr];
   if (!j || set_sec_of(j) != hdr || !set_row_enabled(j))
      for (j = hdr + 1; j < SET_COUNT - 1 && !set_row_enabled(j); j++)
         ;
   if (set_sec_of(j) != hdr || !set_row_enabled(j))
      return;
   g_cursor = j;
   fe_evt("settings_tab tab=%d", hdr);
   fe_evt("settings_row row=%d", g_cursor);
}

/* L / R: the tab before or after the cursor's. */
static void set_tab_step(int dir)
{
   int tab[SET_TABS_MAX], n = set_tabs(tab), k, at = 0;
   const int now = set_sec_of(g_cursor);
   if (n < 2)
      return;
   for (k = 0; k < n; k++)
      if (tab[k] == now)
         at = k;
   set_tab_open(tab[(at + n + dir) % n]);
}

static void set_tab_name(int hdr, char *out, size_t cap)
{
   if (hdr == SET_HDR_RA)     /* "RetroAchievements" is too long for a tab */
      hm_sentence(out, cap, tr("settings.achievements"));
   else
      hm_sentence(out, cap, tr(set_rows[hdr].label));
}

/* The strip under the title.  A tap on a tab is the row id SET_COUNT + its
 * header (screen_settings_page). */
static void set_tabs_draw(void)
{
   int tab[SET_TABS_MAX], n = set_tabs(tab), k;
   const int now = set_sec_of(g_cursor);
   const float y = 74.0f, h = 46.0f, gap = 4.0f, pad = 14.0f;
   const float left = 60.0f, right = VS_W - 60.0f;
   float w[SET_TABS_MAX], x, total = 0.0f, mid = 0.0f, off = 0.0f;
   char name[40];

   for (k = 0; k < n; k++)
   {
      set_tab_name(tab[k], name, sizeof(name));
      w[k] = vs_text_w(VS_CAPTION, name) + 2.0f * pad;
      if (tab[k] == now)
         mid = total + w[k] * 0.5f;
      total += w[k] + (k + 1 < n ? gap : 0.0f);
   }
   if (total > right - left)
   {
      off = mid - (right - left) * 0.5f;
      if (off < 0.0f)
         off = 0.0f;
      if (off > total - (right - left))
         off = total - (right - left);
   }
   if (g_set_tab_last < 0)
      g_set_tab_off = off;
   else
      g_set_tab_off += (off - g_set_tab_off) * 0.3f;

   vs_rrect(16.0f, y - 4.0f, VS_W - 32.0f, h + 8.0f, (h + 8.0f) * 0.5f,
            VS_HEX(0x0B1124, 215));
   vs_text_c(VS_CAPTION, 40.0f, y + 11.0f, "L", HC_TEXT3);
   vs_text_c(VS_CAPTION, VS_W - 40.0f, y + 11.0f, "R", HC_TEXT3);
   UI_TCH_BTN(PSP_CTRL_LTRIGGER, 8, (int)(y / 2) - 4, 26, (int)(h / 2) + 8);
   UI_TCH_BTN(PSP_CTRL_RTRIGGER, VID_SCR_W - 34, (int)(y / 2) - 4, 26,
              (int)(h / 2) + 8);

   x = left - g_set_tab_off;
   if (total < right - left)
      x = left + (right - left - total) * 0.5f;
   for (k = 0; k < n; x += w[k] + gap, k++)
   {
      /* whole tabs only: a name cut at the edge reads as a mistake */
      if (x < left - 1.0f || x + w[k] > right + 1.0f)
         continue;
      set_tab_name(tab[k], name, sizeof(name));
      if (tab[k] == now)
         vs_rrect(x, y, w[k], h, h * 0.5f, VS_HEX(0xF5F7FC, 255));
      vs_text_c(VS_CAPTION, x + w[k] * 0.5f, y + 11.0f, name,
                tab[k] == now ? VS_HEX(0x0B1124, 255) : HC_TEXT2);
      UI_TCH_ROW(SET_COUNT + tab[k], (int)(x / 2), (int)(y / 2) - 2,
                 (int)(w[k] / 2), (int)(h / 2) + 4);
   }
}

/* ---- the drop-down ------------------------------------------------------- */

#define SET_DD_MAX 257         /* the longest list: Off and USHD_MAX shaders */
#define SET_DD_SEEN 7

static int g_dd_row;           /* the row whose list is open, 0 = none */
static int g_dd_sel, g_dd_top;
static char g_dd_label[SET_DD_MAX][64]; /* made once, when the list opens */

/* A value reached by stepping: the k-th from `from`, and where `now` is. */
static int set_cycle(int (*step)(int, int), int from, int now, int k,
                     int *count)
{
   int v = from, i = 0, pick = from, at = 0;
   do
   {
      if (v == now)
         at = i;
      if (i == k)
         pick = v;
      v = step(v, +1);
      i++;
   } while (v != from && i < SET_DD_MAX);
   if (count)
      *count = i;
   return k < 0 ? at : pick;
}

/* The values of a row, numbered in the order LEFT / RIGHT step through them:
 * how many (0 = no drop-down: fewer than three, or not a plain value). */
static int set_opt_count(int id)
{
   const int con = pcfg_display_console();
   int n = 0;
   if (!set_row_enabled(id))
      return 0;
   switch (id)
   {
   case SET_SCALE:
      (void)set_cycle(vid_scale_step, VID_SCALE_1X, VID_SCALE_1X, 0, &n);
      break;
   case SET_CONN:
      (void)set_cycle(conn_step, UI_CONN_WIFI, UI_CONN_WIFI, 0, &n);
      break;
   case SET_QUALITY:  n = PCFG_QUALITY_MODES; break;
   case SET_FILTER:   n = g_pcfg.quality >= PCFG_QUALITY_2X ? 2 : 5; break;
   case SET_AMBIENT:
   case SET_GRID:
   case SET_LCDGRID:
   case SET_CRT:      n = 11; break;
   case SET_BLEND:    n = pcfg_ghost_modes(con) ? 11 : 0; break;
   case SET_COLOR:    n = pcfg_color_modes(con); break;
   case SET_WIDE:     n = pcfg_wide_modes(con); break;
   case SET_WFILL:    n = 3; break;
   case SET_GPULOOK:  n = 7; break;
   case SET_USHADER:  n = ui_host_ushader_count() + 1; break;
   case SET_GBPAL:    n = fe_host_gb_palette_count(); break;
   case SET_SCREEN:   n = 4; break;
   case SET_NESWIDE:  n = 3; break;
   case SET_LANGUAGE: n = I18N_PSEUDO; break;
   case SET_SHELL:    n = 4; break;
   case SET_HOMEBG:   n = PCFG_HOMEBG_COUNT; break;
   case SET_SELECT:   n = PCFG_SELECT_COUNT; break;
   case SET_FFMULT:   n = (int)(sizeof(ff_steps) / sizeof(ff_steps[0])); break;
   case SET_REWIND:   n = PCFG_REWIND_STEPS; break;
   case SET_QUICK:    n = 3; break;
   case SET_GBCOREGAME:
   case SET_REARGAME: n = 3; break;
   case SET_QUICKGAME: n = 4; break;
   case SET_SORT:     n = 3; break;
   case SET_STICK:    n = 3; break;
   case SET_DELAY:    n = PCFG_LINK_DELAY_MAX + 1; break;
   case SET_PORT2:    n = PCFG_PORT2_MODES; break;
   case SET_SENS:     n = PCFG_SENS_MODES; break;
   case SET_SUN:      n = PCFG_SUN_CLOCK + 1; break;
   case SET_SAVETYPE: n = PCFG_SAVE_MODES; break;
   case SET_CLOCK:    n = PCFG_RTC_MODES; break;
   case SET_WSROT:    n = PCFG_WS_ROT_MODES; break;
   case SET_CAMERA:   n = PCFG_CAM_MODES; break;
   default:           return 0;
   }
   if (n > SET_DD_MAX)
      n = SET_DD_MAX;
   return n >= 3 || ((id == SET_FILTER || id == SET_USHADER) && n == 2) ? n : 0;
}

static const int set_wfill_order[3] = { 1, 2, 0 };
static const int set_filter_order[5] = { VID_FILTER_NEAREST,
   VID_FILTER_BILINEAR, VID_FILTER_SHARP, VID_FILTER_XBRZ, VID_FILTER_SCALE };

/* Which value the row has now. */
static int set_opt_get(int id)
{
   int k, n;
   switch (id)
   {
   case SET_SCALE:
      return set_cycle(vid_scale_step, VID_SCALE_1X, g_pcfg.scale, -1, NULL);
   case SET_CONN:
      return set_cycle(conn_step, UI_CONN_WIFI, g_pcfg.net_conn, -1, NULL);
   case SET_QUALITY:  return g_pcfg.quality;
   case SET_FILTER:
      if (g_pcfg.quality >= PCFG_QUALITY_2X)
         return g_pcfg.filter == VID_FILTER_XBRZ ? 0 : 1;
      if (g_pcfg.quality == PCFG_QUALITY_ORIGINAL)
         return 2;                  /* what is drawn: sharp bilinear */
      for (k = 0; k < 5; k++)
         if (set_filter_order[k] == g_pcfg.filter)
            return k;
      return 0;
   case SET_AMBIENT:  return g_pcfg.glow;
   case SET_GRID:     return g_pcfg.scan;
   case SET_LCDGRID:  return g_pcfg.grid;
   case SET_CRT:      return g_pcfg.crt;
   case SET_BLEND:    return g_pcfg.ghost;
   case SET_COLOR:    return g_pcfg.color;
   case SET_WIDE:     return g_pcfg.wide;
   case SET_WFILL:
      for (k = 0; k < 3; k++)
         if (set_wfill_order[k] == g_pcfg.wide_fill)
            return k;
      return 0;
   case SET_GPULOOK:  return ui_host_gpu_look();
   case SET_USHADER:  return ui_host_ushader_now();
   case SET_GBPAL:
      n = fe_host_gb_palette_count();
      for (k = 0; k < n; k++)
         if (gbpal_order(k) == g_pcfg.gb_palette)
            return k;
      return 0;
   case SET_SCREEN:   return g_pcfg.screen;
   case SET_NESWIDE:  return g_pcfg.nes_wide;
   case SET_LANGUAGE:
      return g_pcfg.language == I18N_PSEUDO ? I18N_AUTO : g_pcfg.language;
   case SET_SHELL:
      return g_pcfg.ui_home ? (g_pcfg.ui_carts ? 1 : 0)
                            : g_pcfg.ui_shell ? 3 : 2;
   case SET_HOMEBG:   return g_pcfg.ui_homebg;
   case SET_SELECT:   return g_pcfg.ui_select;
   case SET_FFMULT:   return ff_step_now();
   case SET_REWIND:
      for (k = 0; k < PCFG_REWIND_STEPS; k++)
         if (pcfg_rewind_steps[k] == g_pcfg.rewind)
            return k;
      return 0;
   case SET_QUICK:
      return g_pcfg.quick_response < 0
             ? app_quick_default(pcfg_display_console()) : g_pcfg.quick_response;
   case SET_GBCOREGAME: return g_pgame.gb_core + 1;
   case SET_REARGAME:   return g_pgame.rear + 1;
   case SET_QUICKGAME:  return g_pgame.quick + 1;
   case SET_SORT:     return g_pcfg.lib_sort;
   case SET_STICK:    return g_pcfg.stick;
   case SET_DELAY:    return g_pcfg.link_delay;
   case SET_PORT2:    return g_pgame.nes_port2;
   case SET_SENS:     return g_pgame.sensor_sens;
   case SET_SUN:      return g_pgame.sunlight;
   case SET_SAVETYPE: return g_pgame.save_type;
   case SET_CLOCK:    return g_pgame.rtc_mode;
   case SET_WSROT:    return g_pgame.ws_rotation;
   case SET_CAMERA:   return g_pgame.camera;
   default:           return 0;
   }
}

/* Write value k into the settings and do NOTHING else: set_opt_label puts
 * the old ones back, set_opt_apply follows it with the row's own step. */
static void set_opt_put(int id, int k)
{
   switch (id)
   {
   case SET_SCALE:
      g_pcfg.scale = set_cycle(vid_scale_step, VID_SCALE_1X, 0, k, NULL);
      break;
   case SET_CONN:
      g_pcfg.net_conn = set_cycle(conn_step, UI_CONN_WIFI, 0, k, NULL);
      break;
   case SET_QUALITY:  g_pcfg.quality = k; break;
   case SET_FILTER:
      if (g_pcfg.quality >= PCFG_QUALITY_2X)
         g_pcfg.filter = k ? VID_FILTER_SCALE : VID_FILTER_XBRZ;
      else
      {
         g_pcfg.quality = PCFG_QUALITY_AUTO;
         g_pcfg.filter = set_filter_order[k];
      }
      break;
   case SET_AMBIENT:  g_pcfg.glow = k; break;
   case SET_GRID:     g_pcfg.scan = k; break;
   case SET_LCDGRID:  g_pcfg.grid = k; break;
   case SET_CRT:      g_pcfg.crt = k; break;
   case SET_BLEND:    g_pcfg.ghost = k; break;
   case SET_COLOR:    g_pcfg.color = k; break;
   case SET_WIDE:     g_pcfg.wide = k; break;
   case SET_WFILL:    g_pcfg.wide_fill = set_wfill_order[k]; break;
   case SET_GBPAL:    g_pcfg.gb_palette = gbpal_order(k); break;
   case SET_SCREEN:   g_pcfg.screen = k; break;
   case SET_NESWIDE:  g_pcfg.nes_wide = k; break;
   case SET_LANGUAGE: g_pcfg.language = k; break;
   case SET_SHELL:
      g_pcfg.ui_home = k <= 1;
      g_pcfg.ui_carts = k == 1;
      g_pcfg.ui_shell = k == 3;
      break;
   case SET_HOMEBG:   g_pcfg.ui_homebg = k; break;
   case SET_SELECT:   g_pcfg.ui_select = k; break;
   case SET_FFMULT:
      pcfg_ff_set_mode(ff_steps[k].mode);
      g_pcfg.ff_audio = ff_steps[k].sound;
      break;
   case SET_REWIND:   g_pcfg.rewind = pcfg_rewind_steps[k]; break;
   case SET_QUICK:    g_pcfg.quick_response = k; break;
   case SET_GBCOREGAME: g_pgame.gb_core = k - 1; break;
   case SET_REARGAME:   g_pgame.rear = k - 1; break;
   case SET_QUICKGAME:  g_pgame.quick = k - 1; break;
   case SET_SORT:     g_pcfg.lib_sort = k; break;
   case SET_STICK:    g_pcfg.stick = k; break;
   case SET_DELAY:    g_pcfg.link_delay = k; break;
   case SET_PORT2:    g_pgame.nes_port2 = k; break;
   case SET_SENS:     g_pgame.sensor_sens = k; break;
   case SET_SUN:      g_pgame.sunlight = k; break;
   case SET_SAVETYPE: g_pgame.save_type = k; break;
   case SET_CLOCK:    g_pgame.rtc_mode = k; break;
   case SET_WSROT:    g_pgame.ws_rotation = k; break;
   case SET_CAMERA:   g_pgame.camera = k; break;
   default:           break;
   }
}

/* What the row would read with value k: the row is asked (set_draw_row in
 * capture) with the value in place, then everything is put back. */
static void set_opt_label(int id, int k, char *out, size_t cap)
{
   static psp_config keep;
   static pcfg_game keep_game;
   out[0] = '\0';
   if (id == SET_USHADER)
   {
      if (k)
         ui_host_ushader_name(k - 1, out, cap);
      else
         snprintf(out, cap, "%s", set_cap(tr("settings.value.off")));
      return;
   }
   if (id == SET_GPULOOK)
   {
      static const char *const L[6] = { TR_KEY("settings.value.off"),
         TR_KEY("settings.value.gpu_lcd"), TR_KEY("settings.value.gpu_lcd_rgb"),
         TR_KEY("settings.value.gpu_lcd_worn"), TR_KEY("settings.value.gpu_crt"),
         TR_KEY("settings.value.gpu_crt_soft") };
      char own[64];
      if (k < 6)
         snprintf(out, cap, "%s", set_cap(tr(L[k])));
      else
         snprintf(out, cap, "%s", ui_host_gpu_own(own, sizeof(own)) == 1
                  ? tr("settings.value.gpu_own_none") : own);
      return;
   }
   if (id == SET_LANGUAGE && k != I18N_AUTO)
   {
      snprintf(out, cap, "%s", i18n_native[k]);
      return;
   }
   keep = g_pcfg;
   keep_game = g_pgame;
   set_opt_put(id, k);
   g_set_capture = out;
   g_set_capture_cap = cap;
   set_draw_row(id, 0);
   g_set_capture = NULL;
   g_pcfg = keep;
   g_pgame = keep_game;
}

static void set_opt_apply(int id, int k)
{
   const int n = set_opt_count(id), now = set_opt_get(id);
   if (!n || k == now)
      return;
   if (id == SET_GPULOOK)
      ui_host_gpu_look_set(k);
   else if (id == SET_USHADER)
      ui_host_ushader_set(k);
   else
   {
      /* one before it, then the row's own RIGHT: what a change costs
       * (saving, the video mode, a toast) happens once, as it always has */
      set_opt_put(id, (k + n - 1) % n);
      settings_adjust(id, +1);
   }
   fe_evt("settings_pick row=%d value=%d", id, k);
}

static void set_dd_open(int id)
{
   const int n = set_opt_count(id);
   int k;
   if (!n)
      return;
   for (k = 0; k < n; k++)
      set_opt_label(id, k, g_dd_label[k], sizeof(g_dd_label[k]));
   g_dd_row = id;
   g_dd_sel = set_opt_get(id);
   if (g_dd_sel < 0 || g_dd_sel >= n)
      g_dd_sel = 0;
   g_dd_top = g_dd_sel - SET_DD_SEEN / 2;
   fe_evt("settings_list row=%d n=%d", id, n);
}

/* The open list takes every button; nothing is left for the page. */
static void set_dd_input(unsigned *edges)
{
   const int n = set_opt_count(g_dd_row);
   if (!n)
      g_dd_row = 0;
   else
   {
      int tap = g_dd_sel;
      if ((tch_rows(&tap, edges) || g_tch.hover_row != TCH_NONE) &&
          tap >= 0 && tap < n)
         g_dd_sel = tap;
      if (*edges & PSP_CTRL_UP)
         g_dd_sel = (g_dd_sel + n - 1) % n;
      if (*edges & PSP_CTRL_DOWN)
         g_dd_sel = (g_dd_sel + 1) % n;
      if (*edges & PSP_CTRL_CROSS)
      {
         set_opt_apply(g_dd_row, g_dd_sel);
         g_dd_row = 0;
      }
      else if (*edges & PSP_CTRL_CIRCLE)
         g_dd_row = 0;
   }
   *edges = 0;
}

/* The list, over the page, by its row (logical y). */
static void set_dd_draw(int row_y)
{
   const int n = set_opt_count(g_dd_row);
   const int seen = n < SET_DD_SEEN ? n : SET_DD_SEEN;
   const float oh = 52.0f, w = 440.0f;
   const float h = oh * (float)seen + 16.0f, x = VS_W - w - 24.0f;
   float y = (float)(row_y * 2) + 44.0f;
   char label[64];
   int i, now;

   if (!n)
      return;
   now = set_opt_get(g_dd_row);
   /* under the row, or above it, and always on the screen */
   if (y + h > 480.0f)
      y = (float)(row_y * 2) - h - 8.0f;
   if (y + h > 480.0f)
      y = 480.0f - h;
   if (y < 128.0f)
      y = 128.0f;
   if (g_dd_sel < g_dd_top)
      g_dd_top = g_dd_sel;
   if (g_dd_sel >= g_dd_top + seen)
      g_dd_top = g_dd_sel - seen + 1;
   if (g_dd_top > n - seen)
      g_dd_top = n - seen;
   if (g_dd_top < 0)
      g_dd_top = 0;

   tch_modal(PSP_CTRL_CIRCLE);
   vs_rect(0, 0, VS_W, VS_H, VS_HEX(0x03050C, 120));
   vs_shadow(x, y + 6.0f, w, h, 22.0f, 24.0f, VS_HEX(0x000000, 150));
   vs_rrect(x, y, w, h, 22.0f, VS_HEX(0x141B33, 255));
   vs_rrect_line(x, y, w, h, 22.0f, 2.0f, VS_HEX(0xFFFFFF, 50));
   for (i = 0; i < seen; i++)
   {
      const int k = g_dd_top + i;
      const float ry = y + 8.0f + oh * (float)i;
      const int sel = k == g_dd_sel;
      if (sel)
         vs_rrect(x + 8.0f, ry + 2.0f, w - 16.0f, oh - 4.0f,
                  (oh - 4.0f) * 0.5f, VS_HEX(0xF5F7FC, 255));
      snprintf(label, sizeof(label), "%s", g_dd_label[k]);
      vs_text_fit(VS_BODY, label, w - 100.0f);
      vs_text(VS_BODY, x + 30.0f, ry + 11.0f, label,
              sel ? VS_HEX(0x0B1124, 255) : HC_TEXT);
      if (k == now)
         vs_circle(x + w - 36.0f, ry + oh * 0.5f, 7.0f,
                   sel ? VS_HEX(0x0B1124, 255) : HC_TEXT);
      UI_TCH_ROW(k, (int)((x + 8.0f) / 2), (int)(ry / 2), (int)((w - 16.0f) / 2),
                 (int)(oh / 2));
   }
   /* more above, more below */
   if (g_dd_top > 0)
      vs_rrect(x + w * 0.5f - 24.0f, y + 2.0f, 48.0f, 4.0f, 2.0f, HC_TEXT3);
   if (g_dd_top + seen < n)
      vs_rrect(x + w * 0.5f - 24.0f, y + h - 6.0f, 48.0f, 4.0f, 2.0f,
               HC_TEXT3);
}

/* The mark beside a value that opens a list (logical row y). */
static void set_dd_mark(int row_y, int sel)
{
   int i;
   for (i = 0; i < 4; i++)
      vid_rect(445 + i, row_y + 8 + i, 7 - 2 * i, 1,
               sel ? C_VALUE : C_ACCENT_DK, 220);
}

#endif /* UI_VITA_SETTINGS_H */
