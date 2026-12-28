/* The start-up of a user core module: linked with a libretro static library
 * (make platform=vita) into a .suprx. MIT licence.
 *
 * The module has its own newlib and its own heap. newlib keeps a thread's
 * state in one TLS slot which the program that loads the module already uses,
 * so the module never touches it: __getreent is replaced (-Wl,--wrap) by one
 * that returns a single state of the module. A core that starts threads of its
 * own shares that state between them. */
#include <stdlib.h>
#include <string.h>
#include <reent.h>
#include <psp2/kernel/modulemgr.h>
#include "rac_abi.h"

#ifndef RAC_HEAP_MB
#define RAC_HEAP_MB 64
#endif

unsigned int _newlib_heap_size_user = RAC_HEAP_MB * 1024u * 1024u;

/* newlib's parts of _start (vitasdk newlib, libc/sys/vita) */
void _init_vita_heap(void);
void _init_vita_malloc(void);
void _init_vita_io(void);
void _free_vita_io(void);
void _free_vita_malloc(void);
void _free_vita_heap(void);
void __libc_init_array(void);
void __libc_fini_array(void);

/* crti.o and crtbegin.o are left out with -nostartfiles */
void _init(void) {}
void _fini(void) {}
void *__dso_handle = &__dso_handle;

/* crt0.o has this one; newlib's _exit refers to it */
void _free_vita_newlib(void)
{
   _free_vita_io();
   _free_vita_malloc();
   _free_vita_heap();
}

static struct _reent g_reent;

struct _reent *__wrap___getreent(void)
{
   return &g_reent;
}

int module_start(SceSize args, const void *argp);
int _start(SceSize args, const void *argp) __attribute__((weak, alias("module_start")));

int module_start(SceSize args, const void *argp)
{
   rac_core_api *api = NULL;
   void *probe;

   if (args == sizeof(api) && argp)
      memcpy(&api, argp, sizeof(api));
   if (!api || api->size != sizeof(*api))
      return SCE_KERNEL_START_SUCCESS;

   _init_vita_heap();
   _REENT_INIT_PTR(&g_reent);
   _init_vita_malloc();
   _init_vita_io();

   api->abi = RAC_ABI_VERSION;
   api->heap_bytes = _newlib_heap_size_user;
   probe = malloc(64);
   if (!probe)
   {
      api->status = RAC_NO_HEAP;
      return SCE_KERNEL_START_SUCCESS;
   }
   free(probe);
   __libc_init_array();

   api->set_environment = retro_set_environment;
   api->set_video_refresh = retro_set_video_refresh;
   api->set_audio_sample = retro_set_audio_sample;
   api->set_audio_sample_batch = retro_set_audio_sample_batch;
   api->set_input_poll = retro_set_input_poll;
   api->set_input_state = retro_set_input_state;
   api->init = retro_init;
   api->deinit = retro_deinit;
   api->api_version = retro_api_version;
   api->get_system_info = retro_get_system_info;
   api->get_system_av_info = retro_get_system_av_info;
   api->reset = retro_reset;
   api->run = retro_run;
   api->load_game = retro_load_game;
   api->unload_game = retro_unload_game;
   api->get_memory_data = retro_get_memory_data;
   api->get_memory_size = retro_get_memory_size;
   api->serialize_size = retro_serialize_size;
   api->serialize = retro_serialize;
   api->unserialize = retro_unserialize;
   api->status = RAC_OK;
   return SCE_KERNEL_START_SUCCESS;
}

int module_stop(SceSize args, const void *argp)
{
   (void)args;
   (void)argp;
   __libc_fini_array();
   _free_vita_newlib();
   return SCE_KERNEL_STOP_SUCCESS;
}

int module_exit(void)
{
   return SCE_KERNEL_STOP_SUCCESS;
}
