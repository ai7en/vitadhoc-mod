#!/usr/bin/env python3
"""Lays out the Retro Adhoc Updater's installable package.

    python3 tools/updater/layout.py BUILD_DIR OUT_DIR ICON

BUILD_DIR holds eboot.bin and param.sfo (made by `make -C updater`); OUT_DIR
gets eboot.bin, sce_sys/param.sfo, sce_sys/icon0.png, LICENSE.txt and
sce_sys/package/head.bin, the package header the system's installer needs.
head.bin is written as make_head_bin in updater/main.c writes it on the
console (the template and the fold of SHA-1 digests are VitaShell's,
GPL-3.0). The VPK carries OUT_DIR as updater/.

Adapted from Pocket Shelf's tools/src/updater.rs (fthdgn, GPL-3.0 for this
folder).  python3 tools/updater/layout.py --check-template TEMPLATE TITLE_ID
EXPECTED  compares a head.bin with the expected one (the self test).
"""
import hashlib
import os
import shutil
import sys

TITLE_ID = "RADHUPDR"


def fpkg_hmac(data):
    sha1 = hashlib.sha1(data).digest()
    buf = bytearray(64)
    buf[0:8] = sha1[4:12]
    buf[8:16] = sha1[4:12]
    buf[16:20] = sha1[12:16]
    buf[20] = sha1[16]
    buf[21] = sha1[1]
    buf[22] = sha1[2]
    buf[23] = sha1[3]
    buf[24:32] = buf[16:24]
    return hashlib.sha1(bytes(buf)).digest()[:16]


def u32(b, at):
    return int.from_bytes(b[at:at + 4], "big")


def head_bin(template, title_id):
    head = bytearray(template)
    head[0x30:0x30 + 48] = bytes(48)
    content_id = ("EP9000-%s_00-0000000000000000" % title_id).encode()
    head[0x30:0x30 + len(content_id)] = content_id
    length = u32(head, 0xD0)
    head[length:length + 16] = fpkg_hmac(bytes(head[:length]))
    offset, length, out = u32(head, 0x8), u32(head, 0x10), u32(head, 0xD4)
    head[out:out + 16] = fpkg_hmac(bytes(head[offset:offset + length - 64]))
    length = u32(head, 0xE8)
    head[length:length + 16] = fpkg_hmac(bytes(head[:length]))
    return bytes(head)


def main(argv):
    if len(argv) == 5 and argv[1] == "--check-template":
        got = head_bin(open(argv[2], "rb").read(), argv[3])
        want = open(argv[4], "rb").read()
        print("head.bin matches" if got == want else "head.bin DIFFERS")
        return 0 if got == want else 1
    if len(argv) != 4:
        print(__doc__)
        return 2
    build, out, icon = argv[1:4]
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(os.path.join(out, "sce_sys", "package"))
    for src, dst in ((os.path.join(build, "eboot.bin"), "eboot.bin"),
                     (os.path.join(build, "param.sfo"), "sce_sys/param.sfo"),
                     (icon, "sce_sys/icon0.png"),
                     (os.path.join(root, "updater", "LICENSE"), "LICENSE.txt")):
        shutil.copyfile(src, os.path.join(out, dst))
    template = open(os.path.join(root, "updater", "head.bin"), "rb").read()
    with open(os.path.join(out, "sce_sys", "package", "head.bin"), "wb") as f:
        f.write(head_bin(template, TITLE_ID))
    print("Retro Adhoc Updater (%s) packaged in %s" % (TITLE_ID, out))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
