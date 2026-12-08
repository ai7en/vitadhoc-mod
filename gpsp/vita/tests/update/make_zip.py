import hashlib, os, struct, sys, zipfile
d = sys.argv[1]; os.makedirs(d, exist_ok=True)
big = os.urandom(300000) + b"A" * 700000
open(d + "/big.bin", "wb").write(big)
open(d + "/empty.bin", "wb").write(b"")
open(d + "/sha.txt", "w").write(hashlib.sha256(big).hexdigest())
eb = b"ELF" + bytes(range(256)) * 4000
open(d + "/eboot.sha", "w").write(hashlib.sha256(eb).hexdigest())
with zipfile.ZipFile(d + "/t.zip", "w", zipfile.ZIP_DEFLATED) as z:
    z.writestr("eboot.bin", eb)
    z.writestr("sce_sys/param.sfo", b"RADH00001" + b"\0" * 50, zipfile.ZIP_STORED)
    z.writestr("sce_sys/", b"")
    z.writestr("assets/a/b.txt", b"hello" * 100)
    z.writestr("empty", b"")
with zipfile.ZipFile(d + "/evil.zip", "w") as z:
    z.writestr("../escape.txt", b"x")
with zipfile.ZipFile(d + "/crc.zip", "w") as z:
    z.writestr("a.txt", b"hello world")
raw = bytearray(open(d + "/crc.zip", "rb").read())
raw[raw.index(b"hello world")] ^= 1
open(d + "/crc.zip", "wb").write(raw)
