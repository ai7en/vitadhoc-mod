#!/usr/bin/env python3
"""shader_user.c: what the user's shader folder gives (files only, no console)."""
import pathlib
import subprocess
import tempfile
import unittest
import zipfile

VITA = pathlib.Path(__file__).resolve().parents[2]
ROOT = VITA.parent          # gpsp/

RUNNER = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "shader_user.h"
int main(int argc, char **argv)
{
   static ushd_list l;
   int i, linear;
   char why[64];
   ushd_scan(argv[1], &l);
   if (argc < 3)
   {
      printf("unpacked=%d bad=%d skipped=%d\n", l.unpacked, l.bad_zips, l.skipped);
      for (i = 0; i < l.count; i++)
         printf("%s\n", l.item[i].name);
      return 0;
   }
   char *s = ushd_load(argv[1], argv[2], &linear, why, sizeof why);
   if (!s)
      printf("why=%s\n", why);
   else
      printf("linear=%d\n%s", linear, s);
   free(s);
   return 0;
}
'''

PASS = "void main_vertex() {}\nfloat4 main_fragment() : COLOR {}\n"


class ShaderFolder(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = pathlib.Path(tempfile.mkdtemp())
        (cls.tmp / "run.c").write_text(RUNNER)
        cls.exe = cls.tmp / "run"
        subprocess.run(["gcc", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
                        "-I", str(VITA), str(cls.tmp / "run.c"), str(VITA / "shader_user.c"),
                        str(VITA / "selfup_pure.c"), "-x", "none", str(cls.stb()), str(ROOT / "frontend-common/fe_util.c"),
                        "-I", str(ROOT / "frontend-common"), "-lm", "-o", str(cls.exe)], check=True)

    @classmethod
    def stb(cls):
        obj = cls.tmp / "stb.o"
        subprocess.run(["gcc", "-c", "-w", "-I", str(ROOT / "psp"), "-I", str(VITA / "third_party/stb"),
                        str(ROOT / "psp/stb_impl.c"), "-o", str(obj)], check=True)
        return obj

    def setUp(self):
        self.dir = pathlib.Path(tempfile.mkdtemp()) / "shaders"

    def put(self, name, text):
        p = self.dir / name
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes(text if isinstance(text, bytes) else text.encode())

    def run_(self, *a):
        return subprocess.run([str(self.exe), str(self.dir), *a], check=True,
                              capture_output=True, text=True).stdout

    def test_makes_the_folder_and_it_is_empty(self):
        self.assertEqual(self.run_(), "unpacked=0 bad=0 skipped=0\n")
        self.assertTrue(self.dir.is_dir())

    def test_lists_shaders_only(self):
        self.put("b.cg", PASS)
        self.put("A.CG", PASS)
        self.put("sub/deep/c.cg", PASS)
        self.put("include.cg", "#define X 1\n")          # no entry points
        self.put("x.glsl", PASS)
        self.put("readme.txt", "hi")
        self.assertEqual(self.run_().split("\n")[1:-1], ["A.CG", "b.cg", "sub/deep/c.cg"])

    def test_presets(self):
        self.put("lcd.cgp", 'shaders = "1"\nshader0 = "shaders/lcd.cg"\nfilter_linear0 = true\n')
        self.put("shaders/lcd.cg", PASS)
        self.put("two.cgp", "shaders = 2\nshader0 = shaders/lcd.cg\nshader1 = shaders/lcd.cg\n")
        self.put("lut.cgp", "shaders = 1\nshader0 = shaders/lcd.cg\ntextures = a\n")
        self.put("out.cgp", "shaders = 1\nshader0 = ../../etc/x.cg\n")
        out = self.run_().split("\n")
        self.assertEqual(out[0], "unpacked=0 bad=0 skipped=3")
        self.assertEqual(out[1:-1], ["lcd.cgp"])         # the preset stands for its .cg
        self.assertTrue(self.run_("lcd.cgp").startswith("linear=1\n" + PASS))
        self.assertEqual(self.run_("two.cgp"), "why=bad_preset\n")

    def test_includes(self):
        self.put("common/defs.inc", "#define ONE 1\n")
        self.put("crt/s.cg", b'\xef\xbb\xbf  #  include "../common/defs.inc"\n' + PASS.encode())
        out = self.run_("crt/s.cg")
        self.assertEqual(out, "linear=0\n#define ONE 1\n\n" + PASS)
        self.put("bad.cg", '#include "../outside.inc"\n' + PASS)
        self.assertEqual(self.run_("bad.cg"), "why=include_outside\n")
        self.put("gone.cg", '#include "none.inc"\n' + PASS)
        self.assertEqual(self.run_("gone.cg"), "why=include_missing\n")
        self.put("loop.cg", '#include "loop.cg"\n' + PASS)
        self.assertEqual(self.run_("loop.cg"), "why=include_too_deep\n")

    def test_archives(self):
        self.dir.mkdir(parents=True)
        with zipfile.ZipFile(self.dir / "pack.zip", "w", zipfile.ZIP_DEFLATED) as z:
            z.writestr("lcd/a.cg", PASS)
            z.writestr("b.cg", PASS)
        with zipfile.ZipFile(self.dir / "evil.zip", "w") as z:
            z.writestr("../evil.cg", PASS)
        self.put("broken.zip", "not a zip")
        out = self.run_().split("\n")
        self.assertEqual(out[0], "unpacked=1 bad=2 skipped=0")
        self.assertEqual(out[1:-1], ["pack/b.cg", "pack/lcd/a.cg"])
        self.assertFalse((self.dir.parent / "evil.cg").exists())
        self.assertTrue(self.run_().startswith("unpacked=0"))     # not again


if __name__ == "__main__":
    unittest.main()
