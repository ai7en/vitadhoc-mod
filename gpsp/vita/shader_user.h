/* SPDX-License-Identifier: MIT */
/* shader_user.h -- the user's own GPU shaders: files only, no console.
 *
 * The folder is <data>/shaders.  It takes RetroArch Cg shaders of ONE pass
 * (main_vertex and main_fragment in one .cg), their #include files, .cgp
 * presets with shaders = 1 (for filter_linear0), and .zip archives of all
 * that, which are unpacked once into a folder of the archive's name.  GLSL
 * shaders, presets of several passes and lookup textures are not taken. */
#ifndef GBADHOC_SHADER_USER_H
#define GBADHOC_SHADER_USER_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define USHD_MAX   256          /* shaders listed                          */
#define USHD_NAME  160          /* a path below the folder                 */
#define USHD_SOURCE_MAX (256u * 1024u)   /* a shader with its includes     */

typedef struct
{
   char name[USHD_NAME];        /* below the folder: "crt/easy.cg"         */
} ushd_item;

typedef struct
{
   ushd_item item[USHD_MAX];
   int       count;
   int       unpacked, bad_zips;  /* archives unpacked now / that failed    */
   int       skipped;             /* .cg / .cgp files not usable            */
} ushd_list;

/* Makes the folder, unpacks new archives and lists what can be used, in name
 * order.  A preset is listed instead of the .cg it names. */
void ushd_scan(const char *dir, ushd_list *out);

/* The index of `name` in the list, or -1. */
int ushd_find(const ushd_list *l, const char *name);

/* The listed entry `name`: the whole Cg text with #include lines replaced by
 * the files (malloc'd), and whether the picture is to be filtered.  NULL with
 * the reason in `why`. */
char *ushd_load(const char *dir, const char *name, int *linear, char *why,
                size_t whylen);

#ifdef __cplusplus
}
#endif

#endif /* GBADHOC_SHADER_USER_H */
