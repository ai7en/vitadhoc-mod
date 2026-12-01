/* SPDX-License-Identifier: MIT OR GPL-2.0-or-later
 * Copyright (c) 2026 Retro Adhoc contributors */
/* ra_offline.h -- RetroAchievements without waiting for the server.
 *
 * The app (ra_vita.c) and the players (pk_ra.cpp) put every request of
 * rcheevos through raoff_plan() before they send it:
 *
 *   - what the server answered for a sign-in, a game's hash, its achievement
 *     set and the account's unlocks (start-session) is kept in
 *     <data>/ra_cache/ and used for 24 hours;
 *   - an unlock is answered at once and written to <data>/ra_queue.txt;
 *   - raoff_sync_tick() sends that queue, once every 24 hours when Wi-Fi is
 *     there (at once when the mode is off).
 *
 * The mode is a setting kept in <data>/retroachievements-offline.txt (default
 * on) together with the time of the last send.  With it off the server
 * answers everything, as before.  No file I/O here runs per frame: a request
 * is made at a game's start or at an unlock. */
#ifndef RA_OFFLINE_H
#define RA_OFFLINE_H

#include <stddef.h>

#include "rc_client.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct raoff_plan
{
   char     key[128];        /* the cache entry the answer fills ("" = none) */
   unsigned game;            /* a start-session: its game (queued unlocks are added) */
   char    *fake;            /* answered here (malloc'd; the plan owns it) */
   int      fake_status;
} raoff_plan;

typedef struct raoff_ctx
{
   const char *user;         /* the signed-in account ("" if none yet) */
   const char *hash;         /* the loaded game's hash ("" if none) */
   unsigned    game_id;      /* its RetroAchievements id (0 = not known) */
   int         online;       /* Wi-Fi is up */
} raoff_ctx;

/* `data` = the data folder; `host` = the server (NULL = retroachievements.org). */
void raoff_init(const char *data, const char *host);
int  raoff_enabled(void);
void raoff_set_enabled(int on);     /* writes the settings file */
int  raoff_waiting(void);           /* unlocks not yet sent */

/* A line for the log (optional). */
void raoff_set_log(void (*fn)(const char *line));
/* Said when a send finished: `sent` unlocks reached the server. */
void raoff_set_notice(void (*fn)(int sent));

/* 1 = the request is answered here (p->fake, p->fake_status); 0 = it goes to
 * the server (p->key says what to keep of the answer).  `post` may be NULL. */
int  raoff_plan_call(const char *post, raoff_plan *p, const raoff_ctx *c);
void raoff_plan_free(raoff_plan *p);

/* The answer the caller should deliver: NULL = `body` as it is; else a
 * malloc'd replacement (the kept answer after a failed call, a start-session
 * with the queued unlocks) and *status / *len are updated.  The answer is kept
 * in the cache when it is a good one. */
char *raoff_answer(const raoff_plan *p, int *status, const char *body,
                   size_t *len);

/* Puts a call in the caller's queue. */
typedef int (*raoff_send_fn)(void *host, const char *url, const char *post,
                             const char *type, rc_client_server_callback_t cb,
                             void *cb_data);

/* Call once per pump.  `busy` = the caller's queue is not empty. */
void raoff_sync_tick(rc_client_t *rc, int online, int busy, raoff_send_fn send,
                     void *host);
void raoff_shutdown(void);

#ifdef __cplusplus
}
#endif
#endif
