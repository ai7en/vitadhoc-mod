/* test_selfup.c -- SHA-256 and the VPK unpacking (selfup_pure.c).
 *
 *    python3 vita/tests/update/make_zip.py DIR   (writes DIR/t.zip, DIR/evil.zip, DIR/sha.txt)
 *    gcc -Wall -Wextra -I vita -I psp -I frontend-common \
 *        vita/tests/update/test_selfup.c vita/selfup_pure.c \
 *        psp/stb_impl.c frontend-common/fe_util.c -o t && ./t DIR
 */
#include <stdio.h>
#include <string.h>
#include "selfup_pure.h"

static int checks, bad;
#define CHECK(c) do { checks++; if (!(c)) { bad++; \
   printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

int main(int argc, char **argv)
{
   char p[600], hex[65], want[80];
   FILE *f;
   if (argc < 2) return 2;
   snprintf(p, sizeof(p), "%s/sha.txt", argv[1]);
   f = fopen(p, "r");
   CHECK(f && fscanf(f, "%64s", want) == 1);
   if (f) fclose(f);
   snprintf(p, sizeof(p), "%s/big.bin", argv[1]);
   CHECK(su_sha256_file(p, hex) == 0 && !strcmp(hex, want));
   CHECK(su_sha256_file("/nonexistent", hex) < 0);
   snprintf(p, sizeof(p), "%s/empty.bin", argv[1]);
   CHECK(su_sha256_file(p, hex) == 0 && !strcmp(hex,
      "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
   snprintf(p, sizeof(p), "%s/t.zip", argv[1]);
   {
      char out[600];
      char a[700], b[700];
      unsigned char x[16];
      snprintf(out, sizeof(out), "%s/out", argv[1]);
      CHECK(su_unpack(p, out) == 4);
      snprintf(a, sizeof(a), "%s/sce_sys/param.sfo", out);
      f = fopen(a, "rb"); CHECK(f && fread(x, 1, 9, f) == 9 && !memcmp(x, "RADH00001", 9)); if (f) fclose(f);
      snprintf(b, sizeof(b), "%s/eboot.bin", out);
      CHECK(su_sha256_file(b, hex) == 0);
      snprintf(a, sizeof(a), "%s/eboot.sha", argv[1]);
      f = fopen(a, "r"); CHECK(f && fscanf(f, "%64s", want) == 1 && !strcmp(want, hex)); if (f) fclose(f);
      snprintf(a, sizeof(a), "%s/empty", out);
      f = fopen(a, "rb"); CHECK(f != NULL); if (f) fclose(f);
   }
   snprintf(p, sizeof(p), "%s/evil.zip", argv[1]);
   CHECK(su_unpack(p, "/tmp/su/evilout") == -2);
   snprintf(p, sizeof(p), "%s/crc.zip", argv[1]);
   CHECK(su_unpack(p, "/tmp/su/crcout") == -3);
   CHECK(su_unpack("/nonexistent", "/tmp/su/x") == -1);
   printf("test_selfup: %s (%d checks, %d failed)\n", bad ? "FAILED" : "OK", checks, bad);
   return bad ? 1 : 0;
}
