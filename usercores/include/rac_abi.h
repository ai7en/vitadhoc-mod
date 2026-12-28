/* The table a user core module (.suprx) hands to Retro Adhoc. MIT licence. */
#ifndef RAC_ABI_H
#define RAC_ABI_H

#include <stdint.h>
#include "libretro.h"

#define RAC_ABI_VERSION 1u

/* status of the module's own start-up */
enum { RAC_OK = 0, RAC_NOT_STARTED = 1, RAC_NO_HEAP = 2 };

typedef struct rac_core_api
{
   /* set by the program before the module is started */
   uint32_t size;               /* sizeof(rac_core_api) */
   /* set by the module */
   uint32_t abi;                /* RAC_ABI_VERSION */
   uint32_t status;             /* RAC_* */
   uint32_t heap_bytes;         /* the module's own heap */

   void (*set_environment)(retro_environment_t);
   void (*set_video_refresh)(retro_video_refresh_t);
   void (*set_audio_sample)(retro_audio_sample_t);
   void (*set_audio_sample_batch)(retro_audio_sample_batch_t);
   void (*set_input_poll)(retro_input_poll_t);
   void (*set_input_state)(retro_input_state_t);
   void (*init)(void);
   void (*deinit)(void);
   unsigned (*api_version)(void);
   void (*get_system_info)(struct retro_system_info *);
   void (*get_system_av_info)(struct retro_system_av_info *);
   void (*reset)(void);
   void (*run)(void);
   bool (*load_game)(const struct retro_game_info *);
   void (*unload_game)(void);
   void *(*get_memory_data)(unsigned);
   size_t (*get_memory_size)(unsigned);
   size_t (*serialize_size)(void);
   bool (*serialize)(void *, size_t);
   bool (*unserialize)(const void *, size_t);
} rac_core_api;

#endif
