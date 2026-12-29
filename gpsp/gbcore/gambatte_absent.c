/* Stands in for Gambatte in a build without it (CLEAN_BUILD=1): creating a
 * machine fails, so the Game Boy games run on the other core.
 * SPDX-License-Identifier: GPL-2.0-or-later */
#include "gambatte_host.h"

int gambatte_host_create(const uint8_t *rom, size_t size, int cgb_console, unsigned rate, const gambatte_host_cb_t *cb)
{
   (void)rom;
   (void)size;
   (void)cgb_console;
   (void)rate;
   (void)cb;
   return -1;
}

void gambatte_host_shutdown(void)
{
}

int gambatte_host_running(void)
{
   return 0;
}

const uint8_t *gambatte_host_header(void)
{
   return NULL;
}

int gambatte_host_run_frame(uint16_t gbcore_buttons)
{
   (void)gbcore_buttons;
   return 0;
}

void gambatte_host_set_skip_render(int skip)
{
   (void)skip;
}

void gambatte_host_set_quiet(int quiet)
{
   (void)quiet;
}

unsigned gambatte_host_sample_rate(void)
{
   return 0;
}

unsigned gambatte_host_frame_width(void)
{
   return 0;
}

unsigned gambatte_host_frame_height(void)
{
   return 0;
}

uint64_t gambatte_host_frame_number(void)
{
   return 0;
}

int gambatte_host_rom_title(char *dst, size_t cap)
{
   (void)dst;
   (void)cap;
   return 0;
}

size_t gambatte_host_save_ram_size(void)
{
   return 0;
}

size_t gambatte_host_cart_ram_size(void)
{
   return 0;
}

int gambatte_host_save_ram_read(void *dst, size_t cap)
{
   (void)dst;
   (void)cap;
   return 0;
}

int gambatte_host_save_ram_write(const void *src, size_t size)
{
   (void)src;
   (void)size;
   return 0;
}

size_t gambatte_host_state_size(void)
{
   return 0;
}

long gambatte_host_state_save(void *dst, size_t cap)
{
   (void)dst;
   (void)cap;
   return 0;
}

int gambatte_host_state_load(const void *src, size_t size)
{
   (void)src;
   (void)size;
   return 0;
}

size_t gambatte_host_ahead_size(void)
{
   return 0;
}

long gambatte_host_ahead_save(void *dst, size_t cap)
{
   (void)dst;
   (void)cap;
   return 0;
}

int gambatte_host_ahead_load(const void *src, size_t size)
{
   (void)src;
   (void)size;
   return 0;
}

int gambatte_host_state_kind(const void *src, size_t size)
{
   (void)src;
   (void)size;
   return 0;
}

void gambatte_host_set_dmg_colors(const uint16_t rgb565[12])
{
   (void)rgb565;
}

void gambatte_host_set_color_correction(int on)
{
   (void)on;
}

void gambatte_host_set_wallclock(time_t (*wallclock)(void))
{
   (void)wallclock;
}

int gambatte_host_cheats_set(const gambatte_host_cheat_t *codes, unsigned count)
{
   (void)codes;
   (void)count;
   return 0;
}

uint32_t gambatte_host_ra_read(uint32_t addr, uint8_t *out, uint32_t len)
{
   (void)addr;
   (void)out;
   (void)len;
   return 0;
}

int gambatte_host_peek(uint16_t addr, void *out, unsigned len)
{
   (void)addr;
   (void)out;
   (void)len;
   return 0;
}

int gambatte_host_poke(uint16_t addr, const void *data, unsigned len)
{
   (void)addr;
   (void)data;
   (void)len;
   return 0;
}

void gambatte_host_regs(uint8_t out[8])
{
   (void)out;
}
