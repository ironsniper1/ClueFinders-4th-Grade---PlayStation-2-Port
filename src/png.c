/* Minimal PNG writer (uncompressed deflate blocks) for headless screenshots. */
#include "common.h"
#include "png.h"

static u32 crc_table[256];
static int crc_ready;

static void crc_init(void) {
    u32 c;
    int n, k;
    for (n = 0; n < 256; n++) {
        c = (u32)n;
        for (k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        crc_table[n] = c;
    }
    crc_ready = 1;
}

static u32 crc_update(u32 c, const u8 *b, size_t n) {
    size_t i;
    if (!crc_ready) crc_init();
    for (i = 0; i < n; i++) c = crc_table[(c ^ b[i]) & 0xFF] ^ (c >> 8);
    return c;
}

static void put32(FILE *f, u32 v) {
    u8 b[4] = { (u8)(v >> 24), (u8)(v >> 16), (u8)(v >> 8), (u8)v };
    fwrite(b, 1, 4, f);
}

static void chunk(FILE *f, const char *type, const u8 *data, u32 len) {
    u32 c;
    put32(f, len);
    fwrite(type, 1, 4, f);
    if (len) fwrite(data, 1, len, f);
    c = crc_update(0xFFFFFFFFu, (const u8 *)type, 4);
    c = crc_update(c, data, len);
    put32(f, c ^ 0xFFFFFFFFu);
}

int png_write_rgb(const char *path, const u8 *rgb, int w, int h) {
    FILE *f = fopen(path, "wb");
    u8 hdr[13];
    size_t raw_len = (size_t)(w * 3 + 1) * h, nblocks = (raw_len + 65534) / 65535, zlen = 2 + raw_len + nblocks * 5 + 4, zp = 0, rp = 0;
    u8 *raw, *z;
    u32 a = 1, b = 0;
    int y;
    size_t i;
    if (!f) return 0;
    raw = xmalloc(raw_len);
    for (y = 0; y < h; y++) {
        raw[y * (w * 3 + 1)] = 0;
        memcpy(raw + y * (w * 3 + 1) + 1, rgb + (size_t)y * w * 3, (size_t)w * 3);
    }
    z = xmalloc(zlen);
    z[zp++] = 0x78; z[zp++] = 0x01;
    while (rp < raw_len) {
        size_t n = raw_len - rp > 65535 ? 65535 : raw_len - rp;
        z[zp++] = (u8)(rp + n == raw_len);
        z[zp++] = (u8)n; z[zp++] = (u8)(n >> 8);
        z[zp++] = (u8)~n; z[zp++] = (u8)(~n >> 8);
        memcpy(z + zp, raw + rp, n);
        zp += n; rp += n;
    }
    for (i = 0; i < raw_len; i++) { a = (a + raw[i]) % 65521; b = (b + a) % 65521; }
    z[zp++] = (u8)(b >> 8); z[zp++] = (u8)b; z[zp++] = (u8)(a >> 8); z[zp++] = (u8)a;
    fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
    hdr[0] = (u8)(w >> 24); hdr[1] = (u8)(w >> 16); hdr[2] = (u8)(w >> 8); hdr[3] = (u8)w;
    hdr[4] = (u8)(h >> 24); hdr[5] = (u8)(h >> 16); hdr[6] = (u8)(h >> 8); hdr[7] = (u8)h;
    hdr[8] = 8; hdr[9] = 2; hdr[10] = 0; hdr[11] = 0; hdr[12] = 0;
    chunk(f, "IHDR", hdr, 13);
    chunk(f, "IDAT", z, (u32)zp);
    chunk(f, "IEND", NULL, 0);
    fclose(f);
    free(raw);
    free(z);
    return 1;
}

int png_write_indexed(const char *path, const u8 *pix, int w, int h, const u8 *pal) {
    u8 *rgb = xmalloc((size_t)w * h * 3);
    int i, r;
    for (i = 0; i < w * h; i++) memcpy(rgb + i * 3, pal + pix[i] * 3, 3);
    r = png_write_rgb(path, rgb, w, h);
    free(rgb);
    return r;
}
