/* SPDX-License-Identifier: MIT OR GPL-2.0-or-later
 * Copyright (c) 2026 VitAdhoc contributors */
/* selfup_pure.c -- see selfup_pure.h. */
#include "selfup_pure.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

/* psp/stb_impl.c builds stb_image with its zlib decoder. */
int stbi_zlib_decode_noheader_buffer(char *obuffer, int olen,
                                     const char *ibuffer, int ilen);
uint32_t fe_crc32(uint32_t crc, const void *data, size_t len);

/* ---- SHA-256 (FIPS 180-4) ------------------------------------------------- */

typedef struct { uint32_t h[8]; uint64_t n; unsigned char buf[64]; unsigned fill; } sha_ctx;

static const uint32_t K[64] = {
   0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
   0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
   0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
   0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
   0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
   0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
   0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
   0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2 };

#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void sha_block(sha_ctx *c, const unsigned char *p)
{
   uint32_t w[64], a, b, cc, d, e, f, g, h, t1, t2;
   int i;
   for (i = 0; i < 16; i++)
      w[i] = ((uint32_t)p[4*i] << 24) | ((uint32_t)p[4*i+1] << 16) |
             ((uint32_t)p[4*i+2] << 8) | p[4*i+3];
   for (i = 16; i < 64; i++)
   {
      uint32_t s0 = ROR(w[i-15], 7) ^ ROR(w[i-15], 18) ^ (w[i-15] >> 3);
      uint32_t s1 = ROR(w[i-2], 17) ^ ROR(w[i-2], 19) ^ (w[i-2] >> 10);
      w[i] = w[i-16] + s0 + w[i-7] + s1;
   }
   a = c->h[0]; b = c->h[1]; cc = c->h[2]; d = c->h[3];
   e = c->h[4]; f = c->h[5]; g = c->h[6]; h = c->h[7];
   for (i = 0; i < 64; i++)
   {
      t1 = h + (ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
      t2 = (ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22)) + ((a & b) ^ (a & cc) ^ (b & cc));
      h = g; g = f; f = e; e = d + t1; d = cc; cc = b; b = a; a = t1 + t2;
   }
   c->h[0] += a; c->h[1] += b; c->h[2] += cc; c->h[3] += d;
   c->h[4] += e; c->h[5] += f; c->h[6] += g; c->h[7] += h;
}

static void sha_init(sha_ctx *c)
{
   static const uint32_t iv[8] = { 0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,
                                   0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19 };
   memcpy(c->h, iv, sizeof(iv));
   c->n = 0;
   c->fill = 0;
}

static void sha_add(sha_ctx *c, const unsigned char *p, size_t n)
{
   c->n += n;
   while (n)
   {
      size_t k = 64 - c->fill;
      if (k > n)
         k = n;
      memcpy(c->buf + c->fill, p, k);
      c->fill += (unsigned)k;
      p += k;
      n -= k;
      if (c->fill == 64)
      {
         sha_block(c, c->buf);
         c->fill = 0;
      }
   }
}

static void sha_hex(sha_ctx *c, char hex[65])
{
   unsigned char pad[72];
   uint64_t bits = c->n * 8;
   unsigned padn = (c->fill < 56 ? 56 : 120) - c->fill, i;
   static const char dg[] = "0123456789abcdef";
   memset(pad, 0, sizeof(pad));
   pad[0] = 0x80;
   for (i = 0; i < 8; i++)
      pad[padn + i] = (unsigned char)(bits >> (56 - 8 * i));
   sha_add(c, pad, padn + 8);
   for (i = 0; i < 32; i++)
   {
      unsigned char b = (unsigned char)(c->h[i / 4] >> (24 - 8 * (i % 4)));
      hex[2*i] = dg[b >> 4];
      hex[2*i+1] = dg[b & 15];
   }
   hex[64] = '\0';
}

int su_sha256_file(const char *path, char hex[65])
{
   static unsigned char buf[16384];
   sha_ctx c;
   size_t n;
   FILE *f = fopen(path, "rb");
   if (!f)
      return -1;
   sha_init(&c);
   while ((n = fread(buf, 1, sizeof(buf), f)) > 0)
      sha_add(&c, buf, n);
   if (ferror(f))
   {
      fclose(f);
      return -1;
   }
   fclose(f);
   sha_hex(&c, hex);
   return 0;
}

/* ---- the ZIP -------------------------------------------------------------- */

static unsigned rd16(const unsigned char *p) { return (unsigned)p[0] | ((unsigned)p[1] << 8); }
static unsigned long rd32(const unsigned char *p)
{
   return (unsigned long)p[0] | ((unsigned long)p[1] << 8) |
          ((unsigned long)p[2] << 16) | ((unsigned long)p[3] << 24);
}

static int safe_name(const char *n, size_t len)
{
   size_t i, seg = 0;
   if (!len || n[0] == '/')
      return 0;
   for (i = 0; i < len; i++)
   {
      if (n[i] == '\\' || n[i] == '\0' || n[i] == ':')
         return 0;
      if (n[i] == '/')
      {
         if (seg == 2 && n[i-1] == '.' && n[i-2] == '.')
            return 0;
         seg = 0;
      }
      else
         seg++;
   }
   if (seg == 2 && n[len-1] == '.' && n[len-2] == '.')
      return 0;
   return 1;
}

static void mkdirs(char *path)          /* every folder along "a/b/c" (not the last name) */
{
   char *p;
   for (p = path + 1; *p; p++)
      if (*p == '/')
      {
         *p = '\0';
         mkdir(path, 0777);
         *p = '/';
      }
}

int su_unpack(const char *zip, const char *dir)
{
   unsigned char *tail = NULL, *cd = NULL;
   unsigned long cd_size, cd_off, pos, fsize, tail_len;
   long i;
   unsigned entries, k;
   int rc = -1, written = 0;
   FILE *f = fopen(zip, "rb");
   char root[512];

   if (!f)
      return -1;
   snprintf(root, sizeof(root), "%s", dir);
   {
      size_t l = strlen(root);
      while (l > 1 && root[l-1] == '/')
         root[--l] = '\0';
   }
   if (fseek(f, 0, SEEK_END) != 0 || (long)(fsize = (unsigned long)ftell(f)) < 22)
      goto done;
   tail_len = fsize < 65557ul ? fsize : 65557ul;
   tail = (unsigned char *)malloc(tail_len);
   if (!tail || fseek(f, (long)(fsize - tail_len), SEEK_SET) != 0 ||
       fread(tail, 1, tail_len, f) != tail_len)
      goto done;
   for (i = (long)tail_len - 22; i >= 0; i--)
      if (rd32(tail + i) == 0x06054b50ul &&
          (unsigned long)(i + 22 + rd16(tail + i + 20)) == tail_len)
         break;
   if (i < 0 || rd16(tail + i + 4) != 0 || rd16(tail + i + 6) != 0)
      goto done;
   entries = rd16(tail + i + 10);
   cd_size = rd32(tail + i + 12);
   cd_off = rd32(tail + i + 16);
   if (entries == 0xFFFF || cd_size == 0xFFFFFFFFul || cd_off == 0xFFFFFFFFul ||
       cd_off > fsize || cd_size > fsize - cd_off || cd_size > (4ul << 20))
      goto done;
   cd = (unsigned char *)malloc(cd_size ? cd_size : 1);
   if (!cd || fseek(f, (long)cd_off, SEEK_SET) != 0 ||
       fread(cd, 1, cd_size, f) != cd_size)
      goto done;
   mkdir(root, 0777);
   for (pos = 0, k = 0; k < entries; k++)
   {
      const unsigned char *e = cd + pos;
      unsigned nlen, xlen, clen, flags, method;
      unsigned long crc, csize, usize, local, off;
      unsigned char hdr[30];
      char path[900];
      const char *nm;
      if (pos + 46 > cd_size || rd32(e) != 0x02014b50ul)
         goto done;
      flags = rd16(e + 8);
      method = rd16(e + 10);
      crc = rd32(e + 16);
      csize = rd32(e + 20);
      usize = rd32(e + 24);
      nlen = rd16(e + 28);
      xlen = rd16(e + 30);
      clen = rd16(e + 32);
      local = rd32(e + 42);
      if (pos + 46 + nlen + xlen + clen > cd_size)
         goto done;
      nm = (const char *)e + 46;
      pos += 46 + nlen + xlen + clen;
      if (!safe_name(nm, nlen) || (flags & 1) || nlen + strlen(root) + 2 >= sizeof(path))
      {
         rc = -2;
         goto done;
      }
      snprintf(path, sizeof(path), "%s/%.*s", root, (int)nlen, nm);
      if (nm[nlen - 1] == '/')
      {
         mkdirs(path);
         mkdir(path, 0777);
         continue;
      }
      if ((method != 0 && method != 8) || usize > SU_UNPACK_MAX_ENTRY ||
          csize > SU_UNPACK_MAX_ENTRY + (SU_UNPACK_MAX_ENTRY >> 4) ||
          csize == 0xFFFFFFFFul || usize == 0xFFFFFFFFul ||
          (method == 0 && csize != usize))
      {
         rc = -2;
         goto done;
      }
      if (fseek(f, (long)local, SEEK_SET) != 0 || fread(hdr, 1, 30, f) != 30 ||
          rd32(hdr) != 0x04034b50ul)
         goto done;
      off = local + 30 + rd16(hdr + 26) + rd16(hdr + 28);
      if (off > fsize || csize > fsize - off || fseek(f, (long)off, SEEK_SET) != 0)
         goto done;
      {
         unsigned char *in = (unsigned char *)malloc(csize ? csize : 1);
         unsigned char *out = method == 8 ? (unsigned char *)malloc(usize ? usize : 1) : in;
         int bad = 0;
         if (!in || !out || fread(in, 1, csize, f) != csize)
            bad = -1;
         else if (method == 8 &&
                  (usize != 0 &&
                   stbi_zlib_decode_noheader_buffer((char *)out, (int)usize,
                                   (const char *)in, (int)csize) != (int)usize))
            bad = -2;
         if (!bad && fe_crc32(0, out, usize) != (uint32_t)crc)
            bad = -3;
         if (!bad)
         {
            FILE *o;
            mkdirs(path);
            o = fopen(path, "wb");
            if (!o || (usize && fwrite(out, 1, usize, o) != usize) || fclose(o) != 0)
               bad = -4;
         }
         if (out != in)
            free(out);
         free(in);
         if (bad)
         {
            rc = bad == -1 ? -1 : bad == -2 ? -3 : bad;
            goto done;
         }
         written++;
      }
   }
   rc = written;
done:
   free(cd);
   free(tail);
   fclose(f);
   return rc;
}
