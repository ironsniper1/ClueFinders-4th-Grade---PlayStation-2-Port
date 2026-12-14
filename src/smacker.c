/* Smacker decoder, written from the published format description (the same one libavcodec's smacker
   decoder follows). Video: four Huffman "big trees" (MMAP, MCLR, FULL, TYPE) decode 4x4 blocks of
   mono, full, skip or fill type; each frame is drawn over the previous one. Audio: per-channel Huffman
   trees code DPCM deltas. */
#include "smacker.h"

/* ---------- bit reader (least significant bit first) ---------- */

typedef struct { const u8 *buf; u32 bits; u32 pos; int err; } Bits;

static void bits_init(Bits *b, const u8 *buf, u32 len) { b->buf = buf; b->bits = len * 8; b->pos = 0; b->err = 0; }
static int getbit(Bits *b) {
    int v;
    if (b->pos >= b->bits) { b->err = 1; return 0; }
    v = (b->buf[b->pos >> 3] >> (b->pos & 7)) & 1;
    b->pos++;
    return v;
}
static u32 getbits(Bits *b, int n) {
    u32 v = 0;
    int i;
    for (i = 0; i < n; i++) v |= (u32)getbit(b) << i;
    return v;
}

/* ---------- 8-bit Huffman tree ---------- */

typedef struct {
    int present;
    int n;
    s16 child[512][2];   /* -1 = leaf */
    u8 value[512];
} Huff8;

static int huff8_node(Bits *b, Huff8 *h, int depth) {
    int idx;
    if (h->n >= 512 || depth > 32 || b->err) { b->err = 1; return 0; }
    idx = h->n++;
    if (!getbit(b)) {
        h->child[idx][0] = h->child[idx][1] = -1;
        h->value[idx] = (u8)getbits(b, 8);
    } else {
        int l = huff8_node(b, h, depth + 1), r;
        r = huff8_node(b, h, depth + 1);
        h->child[idx][0] = (s16)l;
        h->child[idx][1] = (s16)r;
        h->value[idx] = 0;
    }
    return idx;
}

/* present flag, tree, terminating bit */
static void huff8_read(Bits *b, Huff8 *h) {
    h->n = 0;
    h->present = getbit(b);
    if (h->present) {
        huff8_node(b, h, 0);
        getbit(b);
    }
}

static int huff8_get(Bits *b, const Huff8 *h) {
    int i = 0;
    if (!h->present) return 0;
    while (h->child[i][0] >= 0) i = h->child[i][getbit(b)];
    return h->value[i];
}

/* ---------- 16-bit "big" tree with a 3-entry cache ---------- */

#define SMK_NODE 0x80000000u

typedef struct {
    u32 *v;
    int n, cap;
    int last[3];
} BigTree;

typedef struct { Huff8 lo, hi; int esc[3]; BigTree *t; } BigCtx;

static int big_build(Bits *b, BigCtx *c, int depth) {
    BigTree *t = c->t;
    if (depth > 64 || b->err || t->n >= t->cap) { b->err = 1; return 0; }
    if (!getbit(b)) {
        int v = huff8_get(b, &c->lo) | (huff8_get(b, &c->hi) << 8);
        if (v == c->esc[0]) { t->last[0] = t->n; v = 0; }
        else if (v == c->esc[1]) { t->last[1] = t->n; v = 0; }
        else if (v == c->esc[2]) { t->last[2] = t->n; v = 0; }
        t->v[t->n++] = (u32)v;
        return 1;
    } else {
        int at = t->n++, r, r2;
        r = big_build(b, c, depth + 1);
        t->v[at] = SMK_NODE | (u32)r;
        r++;
        r2 = big_build(b, c, depth + 1);
        return r + r2;
    }
}

static int big_read(Bits *b, BigTree *t, u32 size) {
    if (!getbit(b)) {
        /* empty tree: always decodes to 0 */
        t->cap = 2;
        t->v = xcalloc(2, sizeof(u32));
        t->n = 1;
        t->last[0] = t->last[1] = t->last[2] = 1;
        return 1;
    } else {
        BigCtx *c = xcalloc(1, sizeof *c);
        int i;
        huff8_read(b, &c->lo);
        huff8_read(b, &c->hi);
        for (i = 0; i < 3; i++) c->esc[i] = (int)getbits(b, 16);
        t->cap = (int)((size + 3) >> 2) + 4 + 3;
        if (t->cap < 8) t->cap = 8;
        t->v = xcalloc((size_t)t->cap, sizeof(u32));
        t->n = 0;
        t->last[0] = t->last[1] = t->last[2] = -1;
        c->t = t;
        big_build(b, c, 0);
        getbit(b);
        for (i = 0; i < 3; i++) if (t->last[i] == -1) t->last[i] = t->n < t->cap ? t->n++ : 0;
        free(c);
        return !b->err;
    }
}

static void big_reset(BigTree *t) {
    t->v[t->last[0]] = 0;
    t->v[t->last[1]] = 0;
    t->v[t->last[2]] = 0;
}

static int big_get(Bits *b, BigTree *t) {
    u32 *p = t->v, *end = t->v + t->n;
    u32 v;
    while (*p & SMK_NODE) {
        if (getbit(b)) p += *p & ~SMK_NODE;
        p++;
        if (p >= end) { b->err = 1; return 0; }
    }
    v = *p;
    if (v != t->v[t->last[0]]) {
        t->v[t->last[2]] = t->v[t->last[1]];
        t->v[t->last[1]] = t->v[t->last[0]];
        t->v[t->last[0]] = v;
    }
    return (int)v;
}

/* ---------- file ---------- */

struct Smk {
    FILE *f;
    int w, h, frames, frame_us, flags, v4;
    u32 audio_rate[7], audio_size[7];
    u32 *sizes;
    u8 *types;
    long *offsets;
    BigTree mmap, mclr, full, type;
    int cur;
    u8 *pixels;
    u8 pal[768];
    int pal_changed;
    u8 *buf;
    u32 bufcap;
    s16 *audio;
    int audio_n, audio_cap;
};

static const u8 smk_pal6[64] = {
    0x00, 0x04, 0x08, 0x0C, 0x10, 0x14, 0x18, 0x1C, 0x20, 0x24, 0x28, 0x2C, 0x30, 0x34, 0x38, 0x3C,
    0x41, 0x45, 0x49, 0x4D, 0x51, 0x55, 0x59, 0x5D, 0x61, 0x65, 0x69, 0x6D, 0x71, 0x75, 0x79, 0x7D,
    0x82, 0x86, 0x8A, 0x8E, 0x92, 0x96, 0x9A, 0x9E, 0xA2, 0xA6, 0xAA, 0xAE, 0xB2, 0xB6, 0xBA, 0xBE,
    0xC3, 0xC7, 0xCB, 0xCF, 0xD3, 0xD7, 0xDB, 0xDF, 0xE3, 0xE7, 0xEB, 0xEF, 0xF3, 0xF7, 0xFB, 0xFF
};

static const int block_runs[64] = {
    1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30,
    31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57,
    58, 59, 128, 256, 512, 1024, 2048
};

Smk *smk_open(FILE *f) {
    u8 h[104];
    Smk *s;
    u32 trees_size, tsz[4];
    u8 *trees;
    Bits b;
    int i, n;
    long pos;
    if (!f || fread(h, 1, 104, f) != 104) { if (f) fclose(f); return NULL; }
    if (memcmp(h, "SMK2", 4) && memcmp(h, "SMK4", 4)) { fclose(f); return NULL; }
    s = xcalloc(1, sizeof *s);
    s->f = f;
    s->v4 = h[3] == '4';
    s->w = (int)rd32le(h + 4);
    s->h = (int)rd32le(h + 8);
    s->frames = (int)rd32le(h + 12);
    {
        s32 r = (s32)rd32le(h + 16);
        s->frame_us = r > 0 ? r * 1000 : r < 0 ? -r * 10 : 100000;
    }
    s->flags = (int)rd32le(h + 20);
    for (i = 0; i < 7; i++) s->audio_size[i] = rd32le(h + 24 + i * 4);
    trees_size = rd32le(h + 52);
    for (i = 0; i < 4; i++) tsz[i] = rd32le(h + 56 + i * 4);
    for (i = 0; i < 7; i++) s->audio_rate[i] = rd32le(h + 72 + i * 4);
    if (s->w <= 0 || s->h <= 0 || s->w > 2048 || s->h > 2048 || s->frames <= 0 || s->frames > 100000) { smk_close(s); return NULL; }
    n = s->frames + ((s->flags & 1) ? 1 : 0);
    s->sizes = xcalloc((size_t)n, sizeof(u32));
    s->types = xcalloc((size_t)n, 1);
    s->offsets = xcalloc((size_t)n, sizeof(long));
    for (i = 0; i < n; i++) { u8 t[4]; if (fread(t, 1, 4, f) != 4) break; s->sizes[i] = rd32le(t); }
    if (fread(s->types, 1, (size_t)n, f) != (size_t)n) { smk_close(s); return NULL; }
    trees = xmalloc(trees_size + 8);
    memset(trees, 0, trees_size + 8);
    if (fread(trees, 1, trees_size, f) != trees_size) { free(trees); smk_close(s); return NULL; }
    bits_init(&b, trees, trees_size);
    big_read(&b, &s->mmap, tsz[0]);
    big_read(&b, &s->mclr, tsz[1]);
    big_read(&b, &s->full, tsz[2]);
    big_read(&b, &s->type, tsz[3]);
    free(trees);
    if (b.err) { LOGE("smacker: bad Huffman trees\n"); smk_close(s); return NULL; }
    pos = 104 + (long)n * 5 + (long)trees_size;
    for (i = 0; i < n; i++) { s->offsets[i] = pos; pos += (long)(s->sizes[i] & ~3u); }
    s->pixels = xcalloc((size_t)(s->w * s->h), 1);
    return s;
}

void smk_close(Smk *s) {
    if (!s) return;
    if (s->f) fclose(s->f);
    free(s->sizes); free(s->types); free(s->offsets);
    free(s->mmap.v); free(s->mclr.v); free(s->full.v); free(s->type.v);
    free(s->pixels); free(s->buf); free(s->audio);
    free(s);
}

int smk_width(const Smk *s) { return s->w; }
int smk_height(const Smk *s) { return s->h; }
int smk_frames(const Smk *s) { return s->frames; }
int smk_frame_us(const Smk *s) { return s->frame_us; }
int smk_audio_rate(const Smk *s) { return (s->audio_rate[0] & 0x40000000u) ? (int)(s->audio_rate[0] & 0xFFFFFF) : 0; }
const u8 *smk_pixels(const Smk *s) { return s->pixels; }
const u8 *smk_palette(const Smk *s) { return s->pal; }
int smk_palette_changed(const Smk *s) { return s->pal_changed; }
const s16 *smk_audio(const Smk *s, int *n) { *n = s->audio_n; return s->audio; }

static const u8 *read_palette(Smk *s, const u8 *p, const u8 *end) {
    u8 old[768];
    int size = p < end ? p[0] * 4 : 0, sz = 0, k = 1;
    memcpy(old, s->pal, 768);
    if (size <= 0 || p + size > end) return end;
    while (sz < 256 && k < size) {
        u8 t = p[k++];
        if (t & 0x80) {
            sz += (t & 0x7F) + 1;                       /* keep entries */
        } else if (t & 0x40) {
            int off = k < size ? p[k++] : 0, j = (t & 0x3F) + 1;
            while (j-- > 0 && sz < 256 && off < 256) {  /* copy from the old palette */
                memcpy(s->pal + sz * 3, old + off * 3, 3);
                sz++; off++;
            }
        } else {
            if (k + 2 > size) break;
            s->pal[sz * 3] = smk_pal6[t & 0x3F];
            s->pal[sz * 3 + 1] = smk_pal6[p[k++] & 0x3F];
            s->pal[sz * 3 + 2] = smk_pal6[p[k++] & 0x3F];
            sz++;
        }
    }
    s->pal_changed = 1;
    return p + size;
}

static void decode_audio(Smk *s, const u8 *p, u32 len) {
    u32 flags = s->audio_rate[0];
    int stereo = (flags >> 28) & 1, bits16 = (flags >> 29) & 1;
    s->audio_n = 0;
    if (!(flags & 0x80000000u)) {
        /* uncompressed PCM */
        int n = bits16 ? (int)(len / 2) : (int)len, i;
        if (stereo) n /= 2;
        if (n > s->audio_cap) { s->audio_cap = n; s->audio = xrealloc(s->audio, (size_t)n * sizeof(s16)); }
        for (i = 0; i < n; i++) {
            int step = stereo ? 2 : 1;
            s->audio[i] = bits16 ? (s16)rd16le(p + i * 2 * step) : (s16)(((int)p[i * step] - 128) << 8);
        }
        s->audio_n = n;
        return;
    } else {
        u32 unp;
        Bits b;
        Huff8 *h;
        int st, b16, ntrees, i, pred[2] = { 0, 0 }, n, out = 0;
        if (len < 4) return;
        unp = rd32le(p);
        bits_init(&b, p + 4, len - 4);
        if (!getbit(&b)) return;   /* no data this frame */
        st = getbit(&b);
        b16 = getbit(&b);
        ntrees = 1 << (st + b16);
        h = xcalloc(4, sizeof(Huff8));
        for (i = 0; i < ntrees; i++) huff8_read(&b, &h[i]);
        n = b16 ? (int)(unp / 2) : (int)unp;           /* total samples, all channels */
        if (n / (st + 1) > s->audio_cap) { s->audio_cap = n / (st + 1) + 16; s->audio = xrealloc(s->audio, (size_t)s->audio_cap * sizeof(s16)); }
        if (b16) {
            for (i = st; i >= 0; i--) { u32 v = getbits(&b, 16); pred[i] = (s16)(((v & 0xFF) << 8) | (v >> 8)); }
            for (i = 0; i <= st; i++) if (i == 0) s->audio[out++] = (s16)pred[0];
            for (i = st + 1; i < n && !b.err; i++) {
                if (i & st) {
                    int v = huff8_get(&b, &h[2]) | (huff8_get(&b, &h[3]) << 8);
                    pred[1] = (s16)(pred[1] + (s16)v);
                } else {
                    int v = huff8_get(&b, &h[0]) | (huff8_get(&b, &h[1]) << 8);
                    pred[0] = (s16)(pred[0] + (s16)v);
                    s->audio[out++] = (s16)pred[0];
                }
            }
        } else {
            for (i = st; i >= 0; i--) pred[i] = (int)getbits(&b, 8);
            s->audio[out++] = (s16)((pred[0] - 128) << 8);
            for (i = st + 1; i < n && !b.err; i++) {
                if (i & st) {
                    pred[1] = (pred[1] + (s8)huff8_get(&b, &h[1])) & 0xFF;
                } else {
                    pred[0] = (pred[0] + (s8)huff8_get(&b, &h[0])) & 0xFF;
                    s->audio[out++] = (s16)((pred[0] - 128) << 8);
                }
            }
        }
        free(h);
        s->audio_n = out;   /* stereo is mixed down to the left channel */
    }
}

static void decode_video(Smk *s, const u8 *p, u32 len) {
    Bits b;
    int bw = s->w / 4, bh = s->h / 4, blocks = bw * bh, blk = 0, stride = s->w;
    bits_init(&b, p, len);
    big_reset(&s->mmap); big_reset(&s->mclr); big_reset(&s->full); big_reset(&s->type);
    while (blk < blocks && !b.err) {
        int type = big_get(&b, &s->type);
        int run = block_runs[(type >> 2) & 0x3F], i, mode;
        switch (type & 3) {
        case 0: /* mono: two colours and a 16-bit map */
            while (run-- > 0 && blk < blocks) {
                int clr = big_get(&b, &s->mclr), map = big_get(&b, &s->mmap);
                u8 hi = (u8)(clr >> 8), lo = (u8)clr;
                u8 *out = s->pixels + (blk / bw) * 4 * stride + (blk % bw) * 4;
                for (i = 0; i < 4; i++) {
                    out[0] = (map & 1) ? hi : lo;
                    out[1] = (map & 2) ? hi : lo;
                    out[2] = (map & 4) ? hi : lo;
                    out[3] = (map & 8) ? hi : lo;
                    map >>= 4;
                    out += stride;
                }
                blk++;
            }
            break;
        case 1: /* full: every pixel coded */
            mode = 0;
            if (s->v4) { if (getbit(&b)) mode = 1; else if (getbit(&b)) mode = 2; }
            while (run-- > 0 && blk < blocks) {
                u8 *out = s->pixels + (blk / bw) * 4 * stride + (blk % bw) * 4;
                int pix, pix2;
                if (mode == 0) {
                    for (i = 0; i < 4; i++) {
                        pix = big_get(&b, &s->full);
                        out[2] = (u8)pix; out[3] = (u8)(pix >> 8);
                        pix = big_get(&b, &s->full);
                        out[0] = (u8)pix; out[1] = (u8)(pix >> 8);
                        out += stride;
                    }
                } else if (mode == 1) {
                    for (i = 0; i < 2; i++) {
                        pix = big_get(&b, &s->full);
                        out[0] = out[1] = (u8)pix; out[2] = out[3] = (u8)(pix >> 8);
                        out += stride;
                        out[0] = out[1] = (u8)pix; out[2] = out[3] = (u8)(pix >> 8);
                        out += stride;
                    }
                } else {
                    for (i = 0; i < 2; i++) {
                        pix2 = big_get(&b, &s->full);
                        pix = big_get(&b, &s->full);
                        out[0] = (u8)pix; out[1] = (u8)(pix >> 8); out[2] = (u8)pix2; out[3] = (u8)(pix2 >> 8);
                        out += stride;
                        out[0] = (u8)pix; out[1] = (u8)(pix >> 8); out[2] = (u8)pix2; out[3] = (u8)(pix2 >> 8);
                        out += stride;
                    }
                }
                blk++;
            }
            break;
        case 2: /* skip: keep the previous frame */
            while (run-- > 0 && blk < blocks) blk++;
            break;
        case 3: /* fill with one colour */
            mode = type >> 8;
            while (run-- > 0 && blk < blocks) {
                u8 *out = s->pixels + (blk / bw) * 4 * stride + (blk % bw) * 4;
                for (i = 0; i < 4; i++) { memset(out, mode, 4); out += stride; }
                blk++;
            }
            break;
        }
    }
    (void)bh;
}

int smk_next(Smk *s) {
    u32 size;
    const u8 *p, *end;
    int t, k;
    if (s->cur >= s->frames) return 0;
    size = s->sizes[s->cur] & ~3u;
    if (size > s->bufcap) { s->bufcap = size + 64; s->buf = xrealloc(s->buf, s->bufcap); }
    if (fseek(s->f, s->offsets[s->cur], SEEK_SET) != 0 || fread(s->buf, 1, size, s->f) != size) return 0;
    t = s->types[s->cur];
    s->cur++;
    p = s->buf;
    end = s->buf + size;
    s->pal_changed = 0;
    s->audio_n = 0;
    if (t & 1) p = read_palette(s, p, end);
    for (k = 0; k < 7; k++) {
        if (t & (2 << k)) {
            u32 len;
            if (p + 4 > end) return 0;
            len = rd32le(p);
            if (len < 4 || p + len > end) return 0;
            if (k == 0) decode_audio(s, p + 4, len - 4);
            p += len;
        }
    }
    if (p < end) decode_video(s, p, (u32)(end - p));
    return 1;
}
