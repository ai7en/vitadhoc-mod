/* SPDX-License-Identifier: MIT OR GPL-2.0-or-later
 * Copyright (c) 2026 VitAdhoc contributors */
/* selfup_fetch.h -- one https download into a file, over np_https (its own
 * root certificates, nethttps/np_https_roots.h), following redirects: GitHub
 * answers a release asset's address with a 302 to its storage host.  Only
 * https:// addresses are followed, at most SU_FETCH_HOPS of them.  The frame
 * polls; nothing blocks.  (No Vita calls: tests/onlinehttp runs it against a
 * local TLS server.) */
#ifndef GBADHOC_SELFUP_FETCH_H
#define GBADHOC_SELFUP_FETCH_H

#include <stdint.h>

#include "nethttps/np_https.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SU_FETCH_HOPS 5

typedef struct
{
   NpHttpsHandle h;                     /* 0 = nothing under way */
   char path[NP_HTTPS_MAX_FILE_PATH + 1];
   uint32_t max;
   int hops;
   unsigned long got;                   /* bytes of the file so far */
   char why[96];                        /* the last failure, for the log */
} su_fetch;

/* Starts url -> path (at most max bytes).  0 = started. */
int su_fetch_start(su_fetch *f, const char *url, const char *path, uint32_t max);
/* 0 = still running, 1 = the file is there, -1 = failed (f->why). */
int su_fetch_poll(su_fetch *f);
void su_fetch_cancel(su_fetch *f);

#ifdef __cplusplus
}
#endif

#endif /* GBADHOC_SELFUP_FETCH_H */
