/* ui_vita_reader.h -- a game's whole description, and its translation.
 *
 * Opened by a tap on the description window of Home.  The text is
 * ScreenScraper's synopsis (<root>/desc/<name>.txt, fetched here when no job
 * has saved it yet), else the first lines of Wikipedia from gamedb.  The
 * translation is MyMemory's free service, a piece of at most 500 bytes per
 * request, kept in <root>/desc/<name>.<lang>.tr.
 *
 * Included by psp/ui_psp.c under -DVITA just after ui_vita_home.h. */
#ifndef UI_VITA_READER_H
#define UI_VITA_READER_H

#include "ra_http.h"

#ifndef TR_API
#define TR_API "https://api.mymemory.translated.net/get"
#endif

#define RD_TEXT  8192
#define RD_OUT   20000
#define RD_PIECE 450

enum { RD_F_NONE, RD_F_WANT, RD_F_RUN };
enum { RD_T_NONE, RD_T_RUN, RD_T_DONE, RD_T_FAILED, RD_T_LIMIT };

static struct
{
   int rom;
   char stem[256], name[160], path[PSP_FILE_PATH_CAP];
   char text[RD_TEXT], out[RD_OUT];
   char lang[8];                /* the text's                              */
   const char *want, *want_tr;  /* the interface's, ScreenScraper/MyMemory */
   int ss;                      /* the text is ScreenScraper's             */
   int fetch, missing;          /* RD_F_; the server had none to give      */
   int tr, show_tr, sent;       /* RD_T_; a piece is on its way            */
   size_t at, piece;            /* translated so far, the piece's length   */
   int autotr;
   int off, max;                /* scroll, in touch pixels                 */
} g_rd;

static void rd_langs(const char **ss, const char **tr)
{
   int l = i18n_current();
   *ss = *tr = i18n_code[l];
   if (l == I18N_PTBR) *ss = "pt", *tr = "pt-BR";
   else if (l == I18N_ZHS) *ss = "zh", *tr = "zh-CN";
}

static void rd_file(char *out, size_t cap, const char *stem, const char *tail)
{
   extern char g_dir_base[];
   snprintf(out, cap, "%s/desc/%s%s", g_dir_base, stem, tail);
}

static size_t rd_read(const char *path, char *out, size_t cap)
{
   FILE *f = fopen(path, "rb");
   size_t n = 0;
   if (f)
   {
      n = fread(out, 1, cap - 1, f);
      fclose(f);
   }
   while (n && (out[n - 1] == '\n' || out[n - 1] == '\r'))
      n--;
   out[n] = '\0';
   return n;
}

/* desc/<stem>.txt: the language on the first line.  1 = there is one. */
static int rd_saved(const char *stem, char *lang, size_t lcap, char *text,
                    size_t cap)
{
   static char buf[RD_TEXT + 16];
   char path[700], *nl;
   rd_file(path, sizeof(path), stem, ".txt");
   if (!rd_read(path, buf, sizeof(buf)) || !(nl = strchr(buf, '\n')) || !nl[1])
      return 0;
   *nl = '\0';
   snprintf(lang, lcap, "%s", buf);
   snprintf(text, cap, "%s", nl + 1);
   return 1;
}

static int rd_can_translate(void)
{
   return g_rd.text[0] && strcmp(g_rd.lang, g_rd.want) != 0;
}

/* The translation kept on the card, if it is of this text's language. */
static void rd_load_tr(void)
{
   char path[700], tail[24];
   snprintf(tail, sizeof(tail), ".%s.tr", g_rd.want);
   rd_file(path, sizeof(path), g_rd.stem, tail);
   g_rd.tr = rd_read(path, g_rd.out, sizeof(g_rd.out)) ? RD_T_DONE : RD_T_NONE;
}

static void rd_translate(void)
{
   if (!rd_can_translate())
      return;
   rd_load_tr();
   if (g_rd.tr != RD_T_DONE)
   {
      g_rd.tr = RD_T_RUN;
      g_rd.out[0] = '\0';
      g_rd.at = 0;
      g_rd.sent = 0;
   }
   g_rd.show_tr = 1;
   g_rd.off = 0;
}

/* The next piece of the text: to the end of a paragraph, else of a
 * sentence, else of a word, RD_PIECE bytes at most. */
static size_t rd_piece(const char *s)
{
   size_t i, sentence = 0, word = 0;
   for (i = 0; s[i] && i < RD_PIECE; i++)
   {
      if (s[i] == '\n')
         return i;
      if (s[i] == ' ')
      {
         word = i;
         if (i && strchr(".!?", s[i - 1]))
            sentence = i;
      }
   }
   if (!s[i])
      return i;
   if (sentence > RD_PIECE / 3)
      return sentence;
   if (word)
      return word;
   while (i && ((unsigned char)s[i] & 0xC0) == 0x80)
      i--;
   return i;
}

static void rd_tr_save(void)
{
   char path[700], tail[24];
   FILE *f;
   extern char g_dir_base[];
   snprintf(path, sizeof(path), "%s/desc", g_dir_base);
   mkdir(path, 0777);
   snprintf(tail, sizeof(tail), ".%s.tr", g_rd.want);
   rd_file(path, sizeof(path), g_rd.stem, tail);
   f = fopen(path, "w");
   if (!f)
      return;
   fputs(g_rd.out, f);
   fclose(f);
}

/* "responseStatus" of MyMemory's answer: a number, now and then quoted. */
static int rd_status(const char *json)
{
   const char *p = strstr(json, "\"responseStatus\"");
   if (!p)
      return 0;
   for (p += 16; *p == ':' || *p == ' ' || *p == '"'; p++)
      ;
   return atoi(p);
}

static void rd_tr_pump(void)
{
   static char piece[RD_PIECE + 1], enc[RD_PIECE * 3 + 1], got[2048];
   static char url[RD_PIECE * 3 + 200];
   ra_http_res r;
   if (g_rd.tr != RD_T_RUN || g_rd.fetch != RD_F_NONE)
      return;
   if (!g_rd.sent)
   {
      /* the blanks between pieces are the text's own */
      size_t n = strlen(g_rd.out);
      while ((g_rd.text[g_rd.at] == ' ' || g_rd.text[g_rd.at] == '\n') &&
             n + 1 < sizeof(g_rd.out))
         g_rd.out[n++] = g_rd.text[g_rd.at++];
      g_rd.out[n] = '\0';
      if (!g_rd.text[g_rd.at])
      {
         g_rd.tr = RD_T_DONE;
         rd_tr_save();
         fe_evt("desc_translate done chars=%u", (unsigned)n);
         return;
      }
      g_rd.piece = rd_piece(g_rd.text + g_rd.at);
      memcpy(piece, g_rd.text + g_rd.at, g_rd.piece);
      piece[g_rd.piece] = '\0';
      ss_urlenc(piece, enc, sizeof(enc));
      snprintf(url, sizeof(url), "%s?q=%s&langpair=%s%%7C%s", TR_API, enc,
               g_rd.lang, g_rd.want_tr);
      if (ra_http_submit(url, NULL, NULL) == 0)
         g_rd.sent = 1;                       /* else the slot is taken */
      return;
   }
   if (!ra_http_take(&r))
      return;
   g_rd.sent = 0;
   {
      const char *body = r.body ? r.body : "";
      int said = rd_status(body);
      int ok = r.status == 200 && said == 200 &&
               ss_json_text(body, body + strlen(body), "translatedText", got,
                            sizeof(got)) &&
               got[0] && strncmp(got, "MYMEMORY WARNING", 16) != 0;
      if (ok)
      {
         size_t n = strlen(g_rd.out);
         snprintf(g_rd.out + n, sizeof(g_rd.out) - n, "%s", got);
         g_rd.at += g_rd.piece;
      }
      else
      {
         g_rd.tr = r.status == 429 || said == 429 ||
                   strstr(body, "MYMEMORY WARNING")
                      ? RD_T_LIMIT : RD_T_FAILED;
         g_rd.show_tr = 0;
         fe_evt("desc_translate failed status=%d %s", r.status, r.note);
      }
   }
   free(r.body);
}

static void rd_fetch_pump(void)
{
   char m[160];
   int got = 0, r;
   if (g_rd.fetch == RD_F_WANT)
   {
      if (ss_busy())
      {
         /* a cartridge picture under way: let it end */
         if (ss_quiet())
         {
            r = ss_pump(m, sizeof(m), &got);
            if (r == SS_DONE || r == SS_FAILED)
               hm_cart_done(r);
         }
         return;
      }
      if (!ra_http_idle())
         return;
      ss_desc_lang(g_rd.want);
      if (ss_desc(g_dir_base, g_rd.path, g_roms[g_rd.rom].base,
                  g_pcfg.console) != 0)
      {
         g_rd.fetch = RD_F_NONE;
         g_rd.missing = 1;
         return;
      }
      ss_cart_name(g_rd.stem);
      g_rd.fetch = RD_F_RUN;
      return;
   }
   if (g_rd.fetch != RD_F_RUN)
      return;
   r = ss_pump(m, sizeof(m), &got);
   if (r == SS_WORKING)
      return;
   fe_evt("ss_desc result=%d %s", r, ss_detail());
   g_rd.fetch = RD_F_NONE;
   if (rd_saved(g_rd.stem, g_rd.lang, sizeof(g_rd.lang), g_rd.text,
                sizeof(g_rd.text)))
   {
      g_rd.ss = 1;
      g_rd.off = 0;
      g_rd.show_tr = 0;
      g_rd.tr = RD_T_NONE;
      if (g_rd.autotr)
         rd_translate();
   }
   else
   {
      g_rd.missing = 1;
      if (g_rd.autotr)
         rd_translate();
   }
}

static void rd_auto_set(int on)
{
   char path[700];
   extern char g_dir_base[];
   snprintf(path, sizeof(path), "%s/desc", g_dir_base);
   mkdir(path, 0777);
   rd_file(path, sizeof(path), "", "auto_translate");
   if (on)
   {
      FILE *f = fopen(path, "w");
      if (f)
         fclose(f);
   }
   else
      remove(path);
   g_rd.autotr = on;
}

/* The paragraphs of `s` wrapped to `w`, from `y`; returns the height. */
static float rd_draw_text(const char *s, float x, float y, float w)
{
   static char para[RD_OUT];
   float lh = (float)vs_line_h(VS_BODY) + 4.0f, h = 0;
   while (*s)
   {
      size_t n = strcspn(s, "\n");
      if (n)
      {
         snprintf(para, sizeof(para), "%.*s", (int)n, s);
         h += lh * vs_text_wrap(VS_BODY, x, y + h, w, 600, 4, para, HC_TEXT);
      }
      else
         h += lh * 0.5f;
      s += n;
      if (*s == '\n')
         s++;
   }
   return h;
}

static int rd_screen(unsigned edges, unsigned pad)
{
   static tch_scroll_t ts;
   char line[200];
   const char *body = g_rd.show_tr && g_rd.out[0] ? g_rd.out : g_rd.text;
   float h, x, top = 104, view = 344;

   if (edges & PSP_CTRL_CIRCLE)
      return 1;
   if (edges & PSP_CTRL_SQUARE)
   {
      rd_auto_set(!g_rd.autotr);
      if (g_rd.autotr && !g_rd.show_tr)
         rd_translate();
   }
   if ((edges & PSP_CTRL_CROSS) && rd_can_translate() && g_rd.tr != RD_T_RUN)
   {
      if (g_rd.show_tr)
         g_rd.show_tr = 0, g_rd.off = 0;
      else
         rd_translate();
   }
   rd_fetch_pump();
   rd_tr_pump();

   hm_backdrop(g_rd.rom, 0.0f);
   vs_rrect(0, 0, VS_W, VS_H, 0, VS_HEX(0x060914, 220));
   snprintf(line, sizeof(line), "%s", g_rd.name);
   vs_text_fit(VS_SUB, line, VS_W - 100);
   vs_text(VS_SUB, 48, 20, line, HC_TEXT);
   snprintf(line, sizeof(line), "%s%s%s",
            g_rd.ss ? "ScreenScraper"
                    : g_rd.text[0] ? "Wikipedia (CC BY-SA)" : "",
            g_rd.show_tr && g_rd.out[0] ? "  ·  " : "",
            g_rd.show_tr && g_rd.out[0] ? tr("reader.machine") : "");
   vs_text(VS_CAPTION, 48, 64, line, HC_TEXT3);
   {
      const char *note =
         g_rd.fetch != RD_F_NONE ? tr("reader.loading")
       : g_rd.tr == RD_T_RUN ? tr("reader.translating")
       : g_rd.tr == RD_T_FAILED ? tr("reader.no_translation")
       : g_rd.tr == RD_T_LIMIT ? tr("reader.limit") : "";
      if (note[0])
         vs_text(VS_CAPTION, VS_W - 48 - vs_text_w(VS_CAPTION, note), 64, note,
                 VS_ALPHA(hm_tint(g_pcfg.console, 255), 255));
   }

   vs_rrect(32, 96, VS_W - 64, view + 16, 18, HC_GLASS);
   if (g_ui_home && (pad & (PSP_CTRL_UP | PSP_CTRL_DOWN)))
      g_rd.off += pad & PSP_CTRL_DOWN ? 4 : -4;
   if (edges & PSP_CTRL_LTRIGGER) g_rd.off -= (int)view / 2 - 20;
   if (edges & PSP_CTRL_RTRIGGER) g_rd.off += (int)view / 2 - 20;
   tch_scroll(&ts, &g_rd.off, g_rd.max, 16, 48, VID_SCR_W - 32, (int)view / 2 + 8);
   vs_clip(32, top, VS_W - 64, view);
   if (body[0])
      h = rd_draw_text(body, 56, top + 4 - g_rd.off * 2.0f, VS_W - 112);
   else
   {
      h = 0;
      if (g_rd.fetch == RD_F_NONE)
         vs_text(VS_BODY, 56, top + 8, tr("reader.none"), HC_TEXT2);
   }
   vs_clip_off();
   g_rd.max = h + 12 > view ? (int)((h + 12 - view) / 2) + 1 : 0;

   x = 48;
   if (rd_can_translate())
      x = hm_button(x, 466, VS_I_REFRESH,
                    g_rd.show_tr ? tr("reader.original") : tr("reader.translate"),
                    1, PSP_CTRL_CROSS);
   x = hm_button(x, 466, g_rd.autotr ? VS_I_STAR : VS_I_STAR_O,
                 g_rd.autotr ? tr("reader.auto_on") : tr("reader.auto_off"), 0,
                 PSP_CTRL_SQUARE);
   hm_button(x, 466, VS_I_CART, tr("reader.close"), 0, PSP_CTRL_CIRCLE);
   return 0;
}

static void ui_reader_run(const char *rom_dir, int rom)
{
   char path[700];
   memset(&g_rd, 0, sizeof(g_rd));
   g_rd.rom = rom;
   rom_display_name(&g_roms[rom], g_rd.name, sizeof(g_rd.name), 1);
   hm_cart_stem(rom, g_rd.stem, sizeof(g_rd.stem));
   rd_langs(&g_rd.want, &g_rd.want_tr);
   rd_file(path, sizeof(path), "", "auto_translate");
   {
      FILE *f = fopen(path, "rb");
      g_rd.autotr = f != NULL;
      if (f) fclose(f);
   }
   if (rd_saved(g_rd.stem, g_rd.lang, sizeof(g_rd.lang), g_rd.text,
                sizeof(g_rd.text)))
      g_rd.ss = 1;
   else
   {
      const char *blurb = g_hm_blurb_for == rom ? g_hm_blurb : "";
      snprintf(g_rd.text, sizeof(g_rd.text), "%s", blurb);
      snprintf(g_rd.lang, sizeof(g_rd.lang), "en");
      if (ss_configured() &&
          !psp_rom_path_join(g_rd.path, sizeof(g_rd.path), rom_dir,
                             g_roms[rom].name))
         g_rd.fetch = RD_F_WANT;
   }
   if (g_rd.autotr && g_rd.fetch == RD_F_NONE)
      rd_translate();

   browse_backdrop_take();
   g_ov_browse = 1;
   fe_evt("ui_screen name=description from=browser rom=%s saved=%d",
          g_roms[rom].name, g_rd.ss);
   g_prev_pad = 0xFFFFFFFFu;
   while (g_running && !g_sh_quit)
   {
      SceCtrlData pd;
      unsigned edges, pad;
      sceCtrlPeekBufferPositive(&pd, 1);
      pad = ui_demo_running() ? demo_pad() : pd.Buttons;
      edges = vita_frame_begin(&pad);
      browser_demo(++g_bframe, &edges);
      vid_overlay_begin(1);
      if (rd_screen(edges, pad))
      {
         vid_overlay_end();
         break;
      }
      vid_overlay_end();
      osd_draw();
      demo_dump_flush();
      sceDisplayWaitVblankStart();
      vid_swap();
   }
   if (g_rd.sent)
      ra_http_discard();
   if (g_rd.fetch == RD_F_RUN)
      ss_drop_quiet();
   g_ov_browse = 0;
   vid_ambient_drop();
   g_prev_pad = 0xFFFFFFFFu;
   g_hm_desc_for = -1;                    /* the window may have more now */
}

#endif /* UI_VITA_READER_H */
