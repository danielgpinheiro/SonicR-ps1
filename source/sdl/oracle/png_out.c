/* Minimal PNG writer (8-bit RGB, stored deflate blocks): no zlib needed. */
#include "oracle.h"
#include <stdio.h>
#include <stdlib.h>

static uint32_t s_crcTable[256];

static uint32_t crc_update(uint32_t c, const unsigned char *p, size_t n)
{
    if (!s_crcTable[1]) {
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t k = i;
            for (int b = 0; b < 8; b++) k = (k & 1) ? 0xEDB88320u ^ (k >> 1) : k >> 1;
            s_crcTable[i] = k;
        }
    }
    while (n--) c = s_crcTable[(c ^ *p++) & 0xFF] ^ (c >> 8);
    return c;
}

static void put32(unsigned char *p, uint32_t v)
{
    p[0] = (unsigned char)(v >> 24); p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);  p[3] = (unsigned char)v;
}

static void chunk(FILE *f, const char *type, const unsigned char *data, uint32_t len)
{
    unsigned char b[4];
    put32(b, len); fwrite(b, 1, 4, f);
    fwrite(type, 1, 4, f);
    if (len) fwrite(data, 1, len, f);
    uint32_t c = crc_update(0xFFFFFFFFu, (const unsigned char *)type, 4);
    c = crc_update(c, data, len) ^ 0xFFFFFFFFu;
    put32(b, c); fwrite(b, 1, 4, f);
}

int oracle_png_write(const char *path, const uint32_t *argb, int w, int h)
{
    size_t row = (size_t)w * 3 + 1, raw = row * (size_t)h;
    size_t blocks = (raw + 65534) / 65535;
    size_t zlen = 2 + raw + blocks * 5 + 4;
    unsigned char *z = malloc(zlen), *p = z;
    if (!z) return 0;
    uint32_t a = 1, b = 0;
    *p++ = 0x78; *p++ = 0x01;
    size_t left = 0;
    for (int y = 0; y < h; y++) {
        for (size_t i = 0; i < row; i++) {
            if (left == 0) {
                size_t done = (size_t)y * row + i, n = raw - done > 65535 ? 65535 : raw - done;
                *p++ = (done + n == raw);
                *p++ = (unsigned char)n; *p++ = (unsigned char)(n >> 8);
                *p++ = (unsigned char)~n; *p++ = (unsigned char)(~n >> 8);
                left = n;
            }
            unsigned char v;
            if (i == 0) v = 0;
            else {
                uint32_t px = argb[(size_t)y * (size_t)w + (i - 1) / 3];
                v = (unsigned char)(px >> (16 - 8 * ((i - 1) % 3)));
            }
            *p++ = v; left--;
            a = (a + v) % 65521; b = (b + a) % 65521;
        }
    }
    put32(p, (b << 16) | a); p += 4;
    FILE *f = fopen(path, "wb");
    if (!f) { free(z); return 0; }
    fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
    unsigned char hdr[13];
    put32(hdr, (uint32_t)w); put32(hdr + 4, (uint32_t)h);
    hdr[8] = 8; hdr[9] = 2; hdr[10] = 0; hdr[11] = 0; hdr[12] = 0;
    chunk(f, "IHDR", hdr, 13);
    chunk(f, "IDAT", z, (uint32_t)(p - z));
    chunk(f, "IEND", NULL, 0);
    fclose(f);
    free(z);
    return 1;
}
