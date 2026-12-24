#!/usr/bin/env python3
"""The scrambled login comes back whole, and is not readable in the program."""
import os
import pathlib
import subprocess
import sys
import tempfile
import unittest

HERE = pathlib.Path(__file__).resolve().parent
PROG = r'''
#include <stddef.h>
#include <stdio.h>
#include "login.h"
int main(void)
{
   char id[48], pw[48];
   ss_builtin_login(id, sizeof id, pw, sizeof pw);
   printf("[%s][%s]", id, pw);
   return 0;
}
'''


class Scramble(unittest.TestCase):
    def build(self, devid, devpass):
        d = pathlib.Path(tempfile.mkdtemp())
        env = dict(os.environ, SS_DEVID=devid, SS_DEVPASS=devpass)
        out = subprocess.run([sys.executable, str(HERE / "scramble_login.py"), str(d / "login.h")],
                             env=env, check=True, capture_output=True, text=True).stdout
        (d / "t.c").write_text(PROG)
        subprocess.run(["cc", "-O3", "-Wall", "-Werror", "-I", str(d), str(d / "t.c"), "-o", str(d / "t")], check=True)
        got = subprocess.run([str(d / "t")], check=True, capture_output=True, text=True).stdout
        return out, got, (d / "login.h").read_bytes() + (d / "t").read_bytes()

    def test_comes_back_and_is_hidden(self):
        devid, devpass = "FakeDeveloper", "Not-A-Real-Pass_42 !"
        out, got, files = self.build(devid, devpass)
        self.assertEqual(got, "[%s][%s]" % (devid, devpass))
        for secret in (devid, devpass):
            self.assertNotIn(secret.encode(), files)
            self.assertNotIn(secret, out)

    def test_longest(self):
        self.assertEqual(self.build("i" * 47, "p" * 47)[1], "[%s][%s]" % ("i" * 47, "p" * 47))

    def test_none(self):
        self.assertEqual(self.build("", "")[1], "[][]")
        self.assertEqual(self.build("only-id", "")[1], "[][]")


if __name__ == "__main__":
    unittest.main()
