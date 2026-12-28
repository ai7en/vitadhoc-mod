// Retro Adhoc Core Test: loads user core modules (.suprx) and runs them.
// The first stage of user cores: video, sound, buttons, battery saves and a
// log. MIT licence.
//
//   ux0:data/RetroAdhoc/cores/<name>.suprx    the user's cores
//   ux0:data/RetroAdhoc/cores/roms/<name>/    games of that core
//   ux0:data/RetroAdhoc/cores/system/         BIOS files
//   ux0:data/RetroAdhoc/cores/saves/          battery saves
//   ux0:data/RetroAdhoc/cores/log.txt
#include <psp2/audioout.h>
#include <psp2/ctrl.h>
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/modulemgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#include <vita2d.h>

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <algorithm>
#include <string>
#include <vector>

#include "pk_gfx_vita.h"
#include "rac_abi.h"

unsigned int _newlib_heap_size_user = 48u * 1024u * 1024u;
unsigned int sceUserMainThreadStackSize = 1024u * 1024u;

#define ROOT "ux0:data/RetroAdhoc/cores"

static pk::VitaGfx *g_gfx;
static pk::Text *g_text;

// ---- log -----------------------------------------------------------------

static void logf_(const char *fmt, ...)
{
	char line[1024];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(line, sizeof(line), fmt, ap);
	va_end(ap);
	SceUID fd = sceIoOpen(ROOT "/log.txt", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 0666);
	if (fd >= 0) {
		sceIoWrite(fd, line, strlen(line));
		sceIoClose(fd);
	}
}

static void core_log(enum retro_log_level level, const char *fmt, ...)
{
	char line[900];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(line, sizeof(line), fmt, ap);
	va_end(ap);
	logf_("core %d: %s", (int) level, line);
}

// ---- files ---------------------------------------------------------------

static std::vector<std::string> list_files(const std::string &dir, const std::string &exts)
{
	std::vector<std::string> out;
	SceUID d = sceIoDopen(dir.c_str());
	if (d < 0) return out;
	SceIoDirent e;
	memset(&e, 0, sizeof(e));
	while (sceIoDread(d, &e) > 0) {
		if (SCE_S_ISDIR(e.d_stat.st_mode)) continue;
		const char *dot = strrchr(e.d_name, '.');
		bool match = exts.empty();
		for (size_t a = 0; !match && dot && a < exts.size();) {
			size_t b = exts.find('|', a);
			if (b == std::string::npos) b = exts.size();
			match = strcasecmp(dot + 1, exts.substr(a, b - a).c_str()) == 0;
			a = b + 1;
		}
		if (match) out.push_back(e.d_name);
		memset(&e, 0, sizeof(e));
	}
	sceIoDclose(d);
	std::sort(out.begin(), out.end());
	return out;
}

static std::string stem_of(const std::string &name)
{
	size_t dot = name.rfind('.');
	return dot == std::string::npos ? name : name.substr(0, dot);
}

static void read_save(const std::string &path, void *data, size_t n)
{
	SceUID fd = sceIoOpen(path.c_str(), SCE_O_RDONLY, 0);
	if (fd < 0) return;
	int got = sceIoRead(fd, data, n);
	sceIoClose(fd);
	logf_("save read %d of %u bytes\n", got, (unsigned) n);
}

static void write_save(const std::string &path, const void *data, size_t n)
{
	const std::string tmp = path + ".tmp";
	SceUID fd = sceIoOpen(tmp.c_str(), SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
	if (fd < 0) { logf_("save open %08x\n", fd); return; }
	int put = sceIoWrite(fd, data, n);
	sceIoClose(fd);
	if (put != (int) n) { logf_("save short write %d\n", put); return; }
	sceIoRemove(path.c_str());
	int rc = sceIoRename(tmp.c_str(), path.c_str());
	logf_("save written %u bytes rc=%08x\n", (unsigned) n, rc);
}

// ---- sound ---------------------------------------------------------------

#define RING 8192u            // stereo frames, a power of two
#define GRAIN 256u
#define TARGET 2048u          // the producer waits above this fill

static int16_t g_ring[RING * 2];
static unsigned g_head, g_tail;      // head: producer, tail: audio thread
static int g_audio_run;
static double g_rate = 48000.0, g_rs_pos;
static int16_t g_prev[2];

static unsigned ring_fill(void)
{
	return __atomic_load_n(&g_head, __ATOMIC_ACQUIRE) - __atomic_load_n(&g_tail, __ATOMIC_ACQUIRE);
}

static int audio_thread(SceSize, void *)
{
	static int16_t out[2][GRAIN * 2];
	int which = 0;
	int port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, GRAIN, 48000, SCE_AUDIO_OUT_MODE_STEREO);
	if (port < 0) { logf_("audio port %08x\n", port); return 0; }
	while (__atomic_load_n(&g_audio_run, __ATOMIC_ACQUIRE)) {
		unsigned have = ring_fill(), take = have < GRAIN ? have : GRAIN, tail = g_tail;
		memset(out[which], 0, sizeof(out[which]));
		for (unsigned i = 0; i < take; i++) {
			out[which][i * 2] = g_ring[((tail + i) & (RING - 1)) * 2];
			out[which][i * 2 + 1] = g_ring[((tail + i) & (RING - 1)) * 2 + 1];
		}
		__atomic_store_n(&g_tail, tail + take, __ATOMIC_RELEASE);
		sceAudioOutOutput(port, out[which]);
		which ^= 1;
	}
	sceAudioOutReleasePort(port);
	return 0;
}

static void push_frame(int16_t l, int16_t r)
{
	// wait for room: this is what paces a core that is not at 60 Hz
	for (int waits = 0; ring_fill() >= TARGET && waits < 200; waits++)
		sceKernelDelayThread(1000);
	if (ring_fill() >= RING) return;
	unsigned head = g_head;
	g_ring[(head & (RING - 1)) * 2] = l;
	g_ring[(head & (RING - 1)) * 2 + 1] = r;
	__atomic_store_n(&g_head, head + 1, __ATOMIC_RELEASE);
}

// linear resampling from the core's rate to 48 kHz
static size_t audio_batch(const int16_t *data, size_t frames)
{
	const double step = g_rate / 48000.0;
	for (size_t i = 0; i < frames; i++) {
		while (g_rs_pos < 1.0) {
			push_frame((int16_t) (g_prev[0] + (data[i * 2] - g_prev[0]) * g_rs_pos),
			           (int16_t) (g_prev[1] + (data[i * 2 + 1] - g_prev[1]) * g_rs_pos));
			g_rs_pos += step;
		}
		g_rs_pos -= 1.0;
		g_prev[0] = data[i * 2];
		g_prev[1] = data[i * 2 + 1];
	}
	return frames;
}

static void audio_one(int16_t l, int16_t r)
{
	int16_t s[2] = { l, r };
	audio_batch(s, 1);
}

// ---- picture -------------------------------------------------------------

static enum retro_pixel_format g_format = RETRO_PIXEL_FORMAT_0RGB1555;
static pk::Texture *g_tex;
static unsigned g_tw, g_th;
static enum retro_pixel_format g_tex_format;
static std::vector<uint32_t> g_wide;
static std::vector<uint16_t> g_narrow;
static float g_aspect;

static void drop_texture(void)
{
	if (!g_tex) return;
	vita2d_wait_rendering_done();
	g_gfx->tex_free(g_tex);
	g_tex = NULL;
}

static void video_refresh(const void *data, unsigned w, unsigned h, size_t pitch)
{
	if (!data || data == RETRO_HW_FRAME_BUFFER_VALID || !w || !h || w > 2048 || h > 2048) return;
	if (!g_tex || w != g_tw || h != g_th || g_format != g_tex_format) {
		drop_texture();
		g_tex = g_gfx->tex_create((int) w, (int) h,
		                          g_format == RETRO_PIXEL_FORMAT_XRGB8888 ? pk::TEX_RGBA8 : pk::TEX_RGB565);
		g_tw = w;
		g_th = h;
		g_tex_format = g_format;
		logf_("video %ux%u format %d texture %s\n", w, h, (int) g_format, g_tex ? "ok" : "FAILED");
		if (!g_tex) return;
	}
	if (g_format == RETRO_PIXEL_FORMAT_XRGB8888) {
		g_wide.resize((size_t) w * h);
		for (unsigned y = 0; y < h; y++) {
			const uint32_t *s = (const uint32_t *) ((const uint8_t *) data + y * pitch);
			uint32_t *d = &g_wide[(size_t) y * w];
			for (unsigned x = 0; x < w; x++)
				d[x] = 0xFF000000u | ((s[x] & 0xFF) << 16) | (s[x] & 0xFF00) | ((s[x] >> 16) & 0xFF);
		}
		g_gfx->tex_update(g_tex, &g_wide[0], (int) w * 4);
	} else if (g_format == RETRO_PIXEL_FORMAT_0RGB1555) {
		g_narrow.resize((size_t) w * h);
		for (unsigned y = 0; y < h; y++) {
			const uint16_t *s = (const uint16_t *) ((const uint8_t *) data + y * pitch);
			uint16_t *d = &g_narrow[(size_t) y * w];
			for (unsigned x = 0; x < w; x++)
				d[x] = (uint16_t) (((s[x] & 0x7FE0) << 1) | (s[x] & 0x001F));
		}
		g_gfx->tex_update(g_tex, &g_narrow[0], (int) w * 2);
	} else {
		g_gfx->tex_update(g_tex, data, (int) pitch);
	}
}

// ---- buttons -------------------------------------------------------------

static SceCtrlData g_pad;

static void input_poll(void)
{
	sceCtrlPeekBufferPositive(0, &g_pad, 1);
}

static int pad_button(unsigned id)
{
	const unsigned b = g_pad.buttons;
	switch (id) {
	case RETRO_DEVICE_ID_JOYPAD_B: return !!(b & SCE_CTRL_CROSS);
	case RETRO_DEVICE_ID_JOYPAD_A: return !!(b & SCE_CTRL_CIRCLE);
	case RETRO_DEVICE_ID_JOYPAD_Y: return !!(b & SCE_CTRL_SQUARE);
	case RETRO_DEVICE_ID_JOYPAD_X: return !!(b & SCE_CTRL_TRIANGLE);
	case RETRO_DEVICE_ID_JOYPAD_L: return !!(b & SCE_CTRL_LTRIGGER);
	case RETRO_DEVICE_ID_JOYPAD_R: return !!(b & SCE_CTRL_RTRIGGER);
	case RETRO_DEVICE_ID_JOYPAD_SELECT: return !!(b & SCE_CTRL_SELECT);
	case RETRO_DEVICE_ID_JOYPAD_START: return !!(b & SCE_CTRL_START);
	case RETRO_DEVICE_ID_JOYPAD_UP: return (b & SCE_CTRL_UP) || g_pad.ly < 48;
	case RETRO_DEVICE_ID_JOYPAD_DOWN: return (b & SCE_CTRL_DOWN) || g_pad.ly > 208;
	case RETRO_DEVICE_ID_JOYPAD_LEFT: return (b & SCE_CTRL_LEFT) || g_pad.lx < 48;
	case RETRO_DEVICE_ID_JOYPAD_RIGHT: return (b & SCE_CTRL_RIGHT) || g_pad.lx > 208;
	}
	return 0;
}

static int16_t input_state(unsigned port, unsigned device, unsigned index, unsigned id)
{
	if (port != 0) return 0;
	if ((device & RETRO_DEVICE_MASK) == RETRO_DEVICE_JOYPAD) {
		if (id != RETRO_DEVICE_ID_JOYPAD_MASK) return (int16_t) pad_button(id);
		int16_t mask = 0;
		for (unsigned i = 0; i < 16; i++)
			if (pad_button(i)) mask |= (int16_t) (1u << i);
		return mask;
	}
	if ((device & RETRO_DEVICE_MASK) == RETRO_DEVICE_ANALOG && index <= RETRO_DEVICE_INDEX_ANALOG_RIGHT) {
		int v = index == RETRO_DEVICE_INDEX_ANALOG_LEFT ? (id == RETRO_DEVICE_ID_ANALOG_X ? g_pad.lx : g_pad.ly)
		                                                 : (id == RETRO_DEVICE_ID_ANALOG_X ? g_pad.rx : g_pad.ry);
		return (int16_t) ((v - 128) * 256);
	}
	return 0;
}

// ---- environment ---------------------------------------------------------

static bool g_no_game;
static const char *g_system_dir = ROOT "/system";
static const char *g_save_dir = ROOT "/saves";

static bool environment(unsigned cmd, void *data)
{
	switch (cmd) {
	case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY: *(const char **) data = g_system_dir; return true;
	case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *(const char **) data = g_save_dir; return true;
	case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: g_format = *(const enum retro_pixel_format *) data; return true;
	case RETRO_ENVIRONMENT_GET_CAN_DUPE: *(bool *) data = true; return true;
	case RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME: g_no_game = *(const bool *) data; return true;
	case RETRO_ENVIRONMENT_GET_VARIABLE: ((struct retro_variable *) data)->value = NULL; return false;
	case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE: *(bool *) data = false; return true;
	case RETRO_ENVIRONMENT_GET_LOG_INTERFACE: ((struct retro_log_callback *) data)->log = core_log; return true;
	case RETRO_ENVIRONMENT_SET_GEOMETRY: g_aspect = ((const struct retro_game_geometry *) data)->aspect_ratio; return true;
	case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO: {
		const struct retro_system_av_info *av = (const struct retro_system_av_info *) data;
		g_aspect = av->geometry.aspect_ratio;
		if (av->timing.sample_rate > 1000) g_rate = av->timing.sample_rate;
		return true;
	}
	}
	return false;
}

// ---- screens -------------------------------------------------------------

static unsigned pressed_now(void)
{
	static unsigned was = ~0u;
	SceCtrlData p;
	sceCtrlPeekBufferPositive(0, &p, 1);
	unsigned down = p.buttons & ~was;
	was = p.buttons;
	return down;
}

static void frame_begin(void)
{
	vita2d_start_drawing();
	vita2d_clear_screen();
}

static void frame_end(void)
{
	vita2d_end_drawing();
	vita2d_swap_buffers();
}

// returns the chosen row, or -1 for Circle
static int choose(const char *title, const std::vector<std::string> &rows, const char *empty)
{
	int at = 0;
	const int n = (int) rows.size(), page = 11;
	pressed_now();
	for (;;) {
		unsigned down = pressed_now();
		if (down & SCE_CTRL_CIRCLE) return -1;
		if (n && (down & SCE_CTRL_UP)) at = (at + n - 1) % n;
		if (n && (down & SCE_CTRL_DOWN)) at = (at + 1) % n;
		if (n && (down & SCE_CTRL_CROSS)) return at;
		frame_begin();
		g_text->frame();
		g_text->draw(pk::F_TITLE, 40, 30, title, PK_RGBA(255, 255, 255, 255));
		if (!n) g_text->wrap(pk::F_BODY, 40, 110, 880, 4, 4, empty, PK_RGBA(190, 190, 190, 255));
		for (int i = at / page * page; i < n && i < at / page * page + page; i++) {
			float y = 100.0f + (float) (i % page) * 36.0f;
			if (i == at) g_gfx->fill_rect(30, y - 4, 900, 34, PK_RGBA(60, 90, 160, 255));
			g_text->draw(pk::F_BODY, 40, y, g_text->fit(pk::F_BODY, rows[i], 880).c_str(), PK_RGBA(255, 255, 255, 255));
		}
		g_text->draw(pk::F_CAPTION, 40, 510, "Cross: choose   Circle: back   In a game, START + SELECT: leave", PK_RGBA(160, 160, 160, 255));
		frame_end();
	}
}

static void message(const std::string &text)
{
	logf_("message: %s\n", text.c_str());
	std::vector<std::string> none;
	choose("Core test", none, text.c_str());
}

// ---- running a core ------------------------------------------------------

static void play(rac_core_api &core, const std::string &core_name, const retro_system_info &info)
{
	retro_game_info game;
	memset(&game, 0, sizeof(game));
	std::string rom_path, save_name = core_name;
	void *rom = NULL;
	const std::string exts = info.valid_extensions ? info.valid_extensions : "";

	if (!g_no_game) {
		const std::string dir = std::string(ROOT "/roms/") + core_name;
		sceIoMkdir(dir.c_str(), 0777);
		std::vector<std::string> roms = list_files(dir, exts);
		const std::string hint = "No games. Copy files (" + exts + ") to " + dir;
		int at = choose(info.library_name, roms, hint.c_str());
		if (at < 0) return;
		rom_path = dir + "/" + roms[at];
		save_name = stem_of(roms[at]);
		game.path = rom_path.c_str();
		if (!info.need_fullpath) {
			SceUID fd = sceIoOpen(rom_path.c_str(), SCE_O_RDONLY, 0);
			long size = fd >= 0 ? (long) sceIoLseek(fd, 0, SCE_SEEK_END) : -1;
			if (size > 0 && (rom = malloc((size_t) size)) != NULL) {
				sceIoLseek(fd, 0, SCE_SEEK_SET);
				if (sceIoRead(fd, rom, (SceSize) size) != size) { free(rom); rom = NULL; }
			}
			if (fd >= 0) sceIoClose(fd);
			if (!rom) { message("Cannot read " + rom_path); return; }
			game.data = rom;
			game.size = (size_t) size;
		}
	}

	logf_("load_game %s\n", rom_path.empty() ? "(none)" : rom_path.c_str());
	if (!core.load_game(g_no_game ? NULL : &game)) {
		free(rom);
		message("The core did not load the game.");
		return;
	}

	retro_system_av_info av;
	memset(&av, 0, sizeof(av));
	core.get_system_av_info(&av);
	g_aspect = av.geometry.aspect_ratio;
	g_rate = av.timing.sample_rate > 1000 ? av.timing.sample_rate : 48000.0;
	logf_("av %ux%u fps %.2f rate %.0f\n", av.geometry.base_width, av.geometry.base_height, av.timing.fps, g_rate);

	const std::string save_path = std::string(ROOT "/saves/") + save_name + ".srm";
	void *sram = core.get_memory_data(RETRO_MEMORY_SAVE_RAM);
	size_t sram_size = core.get_memory_size(RETRO_MEMORY_SAVE_RAM);
	if (sram && sram_size) read_save(save_path, sram, sram_size);

	g_head = g_tail = 0;
	g_rs_pos = 0;
	g_audio_run = 1;
	SceUID thread = sceKernelCreateThread("rac_audio", audio_thread, 0x10000100 - 10, 0x10000, 0, 0, NULL);
	if (thread >= 0) sceKernelStartThread(thread, 0, NULL);

	unsigned frames = 0;
	for (;;) {
		input_poll();
		if ((g_pad.buttons & (SCE_CTRL_START | SCE_CTRL_SELECT)) == (SCE_CTRL_START | SCE_CTRL_SELECT)) break;
		core.run();
		if (frames == 0 || frames == 60) logf_("frame %u ran\n", frames);
		frames++;
		frame_begin();
		if (g_tex) {
			float aspect = g_aspect > 0 ? g_aspect : (float) g_tw / (float) g_th;
			float h = 544, w = h * aspect;
			if (w > 960) { w = 960; h = w / aspect; }
			g_gfx->tex_draw(g_tex, 0, 0, (float) g_tw, (float) g_th, (960 - w) / 2, (544 - h) / 2, w, h,
			                PK_RGBA(255, 255, 255, 255), true);
		}
		frame_end();
		sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DEFAULT);
	}

	__atomic_store_n(&g_audio_run, 0, __ATOMIC_RELEASE);
	if (thread >= 0) {
		sceKernelWaitThreadEnd(thread, NULL, NULL);
		sceKernelDeleteThread(thread);
	}
	// a core may move its battery memory while running
	sram = core.get_memory_data(RETRO_MEMORY_SAVE_RAM);
	sram_size = core.get_memory_size(RETRO_MEMORY_SAVE_RAM);
	if (sram && sram_size) write_save(save_path, sram, sram_size);
	logf_("unload_game after %u frames\n", frames);
	core.unload_game();
	drop_texture();
	free(rom);
}

static void run_module(const std::string &path, const std::string &name)
{
	static rac_core_api core;
	memset(&core, 0, sizeof(core));
	core.size = sizeof(core);
	core.status = RAC_NOT_STARTED;
	rac_core_api *arg = &core;
	int started = 0;

	logf_("--- module %s\n", path.c_str());
	SceUID module = sceKernelLoadStartModule(path.c_str(), sizeof(arg), &arg, 0, NULL, &started);
	logf_("load %08x start %08x abi %u status %u heap %u\n", module, started, (unsigned) core.abi,
	      (unsigned) core.status, (unsigned) core.heap_bytes);
	char err[64];
	if (module < 0) {
		snprintf(err, sizeof(err), "The module did not load: 0x%08X", (unsigned) module);
		message(err);
		return;
	}
	if (core.abi != RAC_ABI_VERSION || core.status != RAC_OK || core.api_version() != RETRO_API_VERSION) {
		snprintf(err, sizeof(err), "Not a usable core (abi %u, status %u)", (unsigned) core.abi, (unsigned) core.status);
		message(err);
	} else {
		g_no_game = false;
		g_format = RETRO_PIXEL_FORMAT_0RGB1555;
		core.set_environment(environment);
		core.set_video_refresh(video_refresh);
		core.set_audio_sample(audio_one);
		core.set_audio_sample_batch(audio_batch);
		core.set_input_poll(input_poll);
		core.set_input_state(input_state);
		logf_("retro_init\n");
		core.init();
		retro_system_info info;
		memset(&info, 0, sizeof(info));
		core.get_system_info(&info);
		logf_("core %s %s, extensions %s\n", info.library_name, info.library_version,
		      info.valid_extensions ? info.valid_extensions : "");
		play(core, name, info);
		logf_("retro_deinit\n");
		core.deinit();
	}
	int stopped = 0;
	int rc = sceKernelStopUnloadModule(module, 0, NULL, 0, NULL, &stopped);
	logf_("unload %08x stop %08x\n", rc, stopped);
}

int main(void)
{
	sceIoMkdir("ux0:data/RetroAdhoc", 0777);
	sceIoMkdir(ROOT, 0777);
	sceIoMkdir(ROOT "/roms", 0777);
	sceIoMkdir(ROOT "/saves", 0777);
	sceIoMkdir(ROOT "/system", 0777);
	sceIoRemove(ROOT "/log.txt");
	logf_("Retro Adhoc Core Test, abi %u\n", RAC_ABI_VERSION);

	scePowerSetArmClockFrequency(444);
	scePowerSetGpuClockFrequency(222);
	scePowerSetBusClockFrequency(222);
	sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
	vita2d_init();
	vita2d_set_clear_color(0xFF000000);
	g_gfx = new pk::VitaGfx();
	g_text = new pk::Text(g_gfx);

	for (;;) {
		std::vector<std::string> names, paths, rows;
		static const char *const dirs[2] = { "app0:cores", ROOT };
		for (int k = 0; k < 2; k++) {
			std::vector<std::string> found = list_files(dirs[k], "suprx");
			for (size_t i = 0; i < found.size(); i++) {
				names.push_back(stem_of(found[i]));
				paths.push_back(std::string(dirs[k]) + "/" + found[i]);
				rows.push_back(stem_of(found[i]) + (k ? "   (your folder)" : "   (built in)"));
			}
		}
		int at = choose("Retro Adhoc Core Test", rows, "No cores. Copy .suprx files to " ROOT);
		if (at < 0) continue;
		run_module(paths[at], names[at]);
	}
}
