/* SPDX-License-Identifier: MIT OR GPL-2.0-or-later
 * Copyright (c) 2026 VitAdhoc contributors */
/* selfupdate.h -- install a newer Retro Adhoc from inside the app.
 * (Settings > About > Check for updates, with X once a newer version is
 * known.)
 *
 * The running app cannot replace ux0:app/RADH00001, which it is mounted
 * from, so a second small app does the install:
 *
 *  1. The release's RetroAdhoc.vpk is downloaded (selfup_fetch.h: the app's
 *     own TLS client, following GitHub's redirect) to
 *     ux0:data/RetroAdhoc/update/.
 *  2. Its SHA-256 is compared with the digest GitHub lists for the asset
 *     (update_ver.h: upd_asset), and its size with the listed one.
 *  3. The VPK is unpacked to update/pkg (selfup_pure.h); its param.sfo must
 *     name RADH00001.
 *  4. app0:updater/ (the Updater, RADHUPDR; GPL-3, see LICENSING.md) is
 *     copied to update/helper and installed with the system's package
 *     installer (the app's eboot is unsafe for this, see the Makefile).
 *  5. The app exits and starts the Updater, which installs update/pkg over
 *     the app and starts Retro Adhoc again, and writes update/result.txt.
 *
 * Steps 2-4 run on a thread of their own (a 10 MB VPK is seconds of the
 * Vita's CPU and card, not a frame's work); the frame only polls.  The next
 * start reads result.txt (su_take_result), and removes update/ and the
 * Updater app.  Nothing but the Updater's own start runs between the launch
 * request and the exit.
 *
 * The twin (x86) has no installer: su_begin refuses there. */
#ifndef GBADHOC_SELFUPDATE_H
#define GBADHOC_SELFUPDATE_H

#include "update_ver.h"

#ifdef __cplusplus
extern "C" {
#endif

#ifdef RADH_CLEAN              /* a clean build updates to a clean package only */
#define SU_ASSET_NAME "RetroAdhoc-clean.vpk"
#else
#define SU_ASSET_NAME "RetroAdhoc.vpk"
#endif
#define SU_HELPER_ID  "RADHUPDR"

enum { SU_IDLE = 0, SU_DOWNLOAD, SU_PREPARE, SU_READY, SU_FAILED };

/* At start: `root` is the data folder.  Reads update/result.txt left by the
 * Updater (su_take_result), and removes what an earlier update left. */
void su_init(const char *root);

/* The Updater's report from its last run, once: 1 = *ok says whether it
 * installed, `text` its first line. */
int  su_take_result(int *ok, char *text, size_t cap);

/* Starts the update to `version` ("2.0.3", shown to the Updater).  0 =
 * started; -1 = one is under way, the request was refused, or this build
 * cannot. */
int  su_begin(const upd_asset *a, const char *version);

/* Once a frame (UI thread): moves the download on and starts the worker.
 * 1 once when the state became READY or FAILED. */
int  su_poll(void);
int  su_state(void);
int  su_percent(void);                  /* of the download, 0..100 */
/* A game is starting: no request of ours while it runs.  A download stops
 * (SU_IDLE, the row offers it again); a package already downloaded is prepared
 * and waits for the game to end. */
void su_cancel_download(void);
/* A short reason of the last failure, for the log and the toast. */
const char *su_why(void);

/* READY: sends the Updater's launch request and ends this process, which
 * does not return when it works.  Call it last, with the files closed and
 * saved.  Returns when it could not. */
void su_launch(void);

#ifdef __cplusplus
}
#endif

#endif /* GBADHOC_SELFUPDATE_H */
