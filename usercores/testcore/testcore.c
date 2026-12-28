/* A libretro core with no game file, to test core modules: a moving square, a
 * tone, and a check of the module's heap and file access. MIT licence. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "libretro.h"

#define W 320
#define H 240
#define RATE 48000

static retro_environment_t env;
static retro_video_refresh_t video;
static retro_audio_sample_batch_t audio;
static retro_input_poll_t poll_cb;
static retro_input_state_t input;
static uint16_t *fb;
static uint8_t *big;
static int px = 150, py = 110, heap_ok, file_ok;
static unsigned frames, phase;

static void rect(int x, int y, int w, int h, uint16_t c)
{
   int i, j;
   for (j = y; j < y + h; j++)
      for (i = x; i < x + w; i++)
         if (i >= 0 && j >= 0 && i < W && j < H)
            fb[j * W + i] = c;
}

static void check_file(void)
{
   const char *dir = NULL;
   char path[512], back[16] = { 0 };
   FILE *f;
   if (!env(RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY, &dir) || !dir)
      return;
   snprintf(path, sizeof(path), "%s/testcore-check.txt", dir);
   f = fopen(path, "wb");
   if (!f)
      return;
   fputs("retro adhoc", f);
   fclose(f);
   f = fopen(path, "rb");
   if (!f)
      return;
   file_ok = fread(back, 1, 11, f) == 11 && !strcmp(back, "retro adhoc");
   fclose(f);
}

void retro_set_environment(retro_environment_t cb)
{
   bool none = true;
   env = cb;
   env(RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME, &none);
}

void retro_set_video_refresh(retro_video_refresh_t cb) { video = cb; }
void retro_set_audio_sample(retro_audio_sample_t cb) { (void)cb; }
void retro_set_audio_sample_batch(retro_audio_sample_batch_t cb) { audio = cb; }
void retro_set_input_poll(retro_input_poll_t cb) { poll_cb = cb; }
void retro_set_input_state(retro_input_state_t cb) { input = cb; }
unsigned retro_api_version(void) { return RETRO_API_VERSION; }

void retro_init(void)
{
   const size_t n = 16u * 1024u * 1024u;
   struct retro_log_callback log = { 0 };
   fb = calloc(W * H, sizeof(*fb));
   big = malloc(n);
   if (big)
   {
      memset(big, 0x5a, n);
      heap_ok = big[n - 1] == 0x5a;
   }
   check_file();
   if (env(RETRO_ENVIRONMENT_GET_LOG_INTERFACE, &log) && log.log)
      log.log(RETRO_LOG_INFO, "testcore: heap=%d file=%d %.1f\n", heap_ok, file_ok, 1.5);
}

void retro_deinit(void)
{
   free(big);
   free(fb);
   big = NULL;
   fb = NULL;
}

void retro_get_system_info(struct retro_system_info *i)
{
   memset(i, 0, sizeof(*i));
   i->library_name = "Module test";
   i->library_version = "1";
   i->valid_extensions = "";
}

void retro_get_system_av_info(struct retro_system_av_info *i)
{
   memset(i, 0, sizeof(*i));
   i->geometry.base_width = i->geometry.max_width = W;
   i->geometry.base_height = i->geometry.max_height = H;
   i->geometry.aspect_ratio = 4.0f / 3.0f;
   i->timing.fps = 60.0;
   i->timing.sample_rate = RATE;
}

bool retro_load_game(const struct retro_game_info *game)
{
   enum retro_pixel_format fmt = RETRO_PIXEL_FORMAT_RGB565;
   (void)game;
   return fb && env(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &fmt);
}

void retro_run(void)
{
   static int16_t snd[RATE / 60 * 2];
   int i, a;

   poll_cb();
#define KEY(k) input(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_##k)
   px += 2 * (KEY(RIGHT) - KEY(LEFT));
   py += 2 * (KEY(DOWN) - KEY(UP));
   a = KEY(A);

   memset(fb, 0, W * H * sizeof(*fb));
   rect(0, 0, 64, 40, 0xF800);
   rect(64, 0, 64, 40, 0x07E0);
   rect(128, 0, 64, 40, 0x001F);
   /* left block: heap, right block: files; green is good */
   rect(16, 200, 24, 24, heap_ok ? 0x07E0 : 0xF800);
   rect(48, 200, 24, 24, file_ok ? 0x07E0 : 0xF800);
   rect((int)(frames % W), 60, 4, 4, 0xFFFF);
   rect(px, py, 20, 20, a ? 0xFFE0 : 0xFFFF);
   video(fb, W, H, W * sizeof(*fb));

   for (i = 0; i < RATE / 60; i++)
   {
      int16_t v = 0;
      if (a)
         v = (phase++ / 55) & 1 ? 3000 : -3000;
      snd[i * 2] = snd[i * 2 + 1] = v;
   }
   audio(snd, RATE / 60);
   frames++;
}

void retro_reset(void) { px = 150; py = 110; }
void retro_unload_game(void) {}
void retro_set_controller_port_device(unsigned p, unsigned d) { (void)p; (void)d; }
unsigned retro_get_region(void) { return RETRO_REGION_NTSC; }
bool retro_load_game_special(unsigned t, const struct retro_game_info *i, size_t n) { (void)t; (void)i; (void)n; return false; }
void *retro_get_memory_data(unsigned id) { (void)id; return NULL; }
size_t retro_get_memory_size(unsigned id) { (void)id; return 0; }
size_t retro_serialize_size(void) { return 0; }
bool retro_serialize(void *d, size_t n) { (void)d; (void)n; return false; }
bool retro_unserialize(const void *d, size_t n) { (void)d; (void)n; return false; }
void retro_cheat_reset(void) {}
void retro_cheat_set(unsigned i, bool e, const char *c) { (void)i; (void)e; (void)c; }
