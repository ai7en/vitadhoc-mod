/* SPDX-License-Identifier: MIT OR GPL-2.0-or-later
 * Copyright (c) 2026 VitAdhoc contributors */
/* selfup_pure.h -- the in-app update's parts that need no console: SHA-256 of
 * a file and the unpacking of the release's .vpk (a ZIP).  Files only; the
 * tests (tests/update/test_selfup.c) link these and the inflater. */
#ifndef GBADHOC_SELFUP_PURE_H
#define GBADHOC_SELFUP_PURE_H

#ifdef __cplusplus
extern "C" {
#endif

/* The SHA-256 of the file as 64 lower-case hex digits (hex[65]).  0 = done. */
int su_sha256_file(const char *path, char hex[65]);

#define SU_UNPACK_MAX_ENTRY (40ul << 20)   /* the largest file inside a VPK */

/* Unpacks every file of the ZIP into `dir` (made if missing), each checked
 * against its CRC-32.  Stored and deflated entries only; no ZIP64, no
 * encryption; a name that is absolute, has "..", a backslash or a NUL is
 * refused (nothing is written outside `dir`).  Returns the files written, or
 * <0: -1 cannot read/parse, -2 unsupported or unsafe entry, -3 CRC, -4
 * cannot write. */
int su_unpack(const char *zip, const char *dir);

#ifdef __cplusplus
}
#endif

#endif /* GBADHOC_SELFUP_PURE_H */
