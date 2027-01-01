/* cartart.h -- the pictures of the game list's "Cartridges" view.  Pure CPU
 * work on RGBA pixels (0xAABBGGRR), no file or GPU access: menu_files.c calls
 * it on the loader's thread.
 *
 * A game's tile is the first of
 *    <data>/carts/<name>.png|jpg         the player's own cartridge, whole
 *    <data>/carts/label/<name>.png|jpg   the cartridge's sticker, put on a
 *       shell of this app (assets/carts, tools/carts/make_shells.py):
 *       ScreenScraper's (ss_client.h) or the player's own
 *    <data>/carts/ss/<name>.png|jpg      ScreenScraper's picture of the whole
 *       cartridge, for a game it has no sticker of
 *    the bare shell with the game's name.  Box art is never put on one. */
#ifndef GBADHOC_CARTART_H
#define GBADHOC_CARTART_H

#include <stdint.h>

typedef struct
{
   const char *id;          /* carts/<id>.png in the app's folder           */
   int disc;                /* the window is a ring (Sega CD)               */
   int x, y, w, h;          /* where the label's picture goes               */
   int tag_x, tag_y;        /* the region tag: its right end, its middle    */
   int lx, ly, lw, lh, lr;  /* the whole sticker and its corner's radius    */
} cart_shell;

#include "cartart_shells.h"

enum { CART_REG_NONE = 0, CART_REG_USA, CART_REG_EUR, CART_REG_JPN,
       CART_REG_WORLD };

/* NULL for a console without a shell.  `console` = fe_console_t. */
const cart_shell *cartart_shell(int console);
/* The region a file name says: "Game (USA)", "(Europe)", "(J)" ... */
int cartart_region(const char *name);
/* ScreenScraper's region codes, best first for that region; NULL ends. */
const char *const *cartart_ss_regions(int region);
/* `tile` (CART_EDGE squared) holds the shell; put the sticker `art`
 * (aw x ah) over its whole sticker, cut to its shape (a disc: its ring). */
void cartart_label(uint32_t *tile, int console, const uint32_t *art,
                   int aw, int ah);
/* The region tag: on a disc, or on the code strip of a sticker without art. */
void cartart_tag(uint32_t *tile, int console, int region);
/* A whole cartridge picture, with its transparency, fitted into `tile`. */
void cartart_contain(const uint32_t *src, int sw, int sh, uint32_t *tile);

#endif
