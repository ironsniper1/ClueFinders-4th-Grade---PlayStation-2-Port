#include "aseq.h"
#include "rsc.h"

static Aseq *g_aseqs;

static int rd16s(const u8 *p, int be) { return (s16)(be ? rd16be(p) : rd16le(p)); }

Aseq *aseq_parse(int id, u8 *d, u32 len) {
    Aseq *a;
    int be, i;
    u32 p, celbase;
    if (len < 10) { free(d); return NULL; }
    be = d[5] != 0;
    a = xcalloc(1, sizeof *a);
    a->id = id;
    a->data = d;
    a->len = len;
    a->refs = 1;
    a->nseqs = rd16s(d, be);
    a->ncels = rd16s(d + 2, be);
    a->fps = d[4];
    if (a->nseqs < 0 || a->ncels < 0 || 10u + (u32)a->ncels * 4 > len) { free(d); free(a); return NULL; }
    a->seqs = xcalloc((size_t)(a->nseqs ? a->nseqs : 1), sizeof(AseqSeq));
    a->cels = xcalloc((size_t)(a->ncels ? a->ncels : 1), sizeof(AseqCel));
    p = 10 + (u32)a->ncels * 4;
    for (i = 0; i < a->nseqs && p + 4 <= len; i++) {
        const u8 *r = d + p;
        int x = r[0] | ((r[2] & 0x0F) << 8), y = r[1] | ((r[2] & 0xF0) << 4);
        if (x > 0x800) x = 0x800 - x;
        if (y > 0x800) y = 0x800 - y;
        a->seqs[i].regX = x;
        a->seqs[i].regY = y;
        a->seqs[i].flags = r[3];
        p += 4;
    }
    for (i = 0; i < a->nseqs && p + 2 <= len; i++) {
        int n = rd16s(d + p, be), j;
        AseqSeq *s = &a->seqs[i];
        p += 2;
        if (n < 0 || p + (u32)n * 8 > len) n = 0;
        s->nsteps = n;
        s->steps = xcalloc((size_t)(n ? n : 1), sizeof(AseqStep));
        for (j = 0; j < n; j++) {
            s->steps[j].x = (s16)rd16s(d + p, be);
            s->steps[j].y = (s16)rd16s(d + p + 2, be);
            s->steps[j].cel = (s16)rd16s(d + p + 4, be);
            s->steps[j].extra = (s16)rd16s(d + p + 6, be);
            p += 8;
        }
    }
    celbase = p;
    for (i = 0; i < a->ncels; i++) {
        u32 off = (be ? rd32be(d + 10 + i * 4) : rd32le(d + 10 + i * 4)) + celbase;
        AseqCel *c = &a->cels[i];
        if (off + 6 > len) continue;
        c->w = rd16s(d + off + 2, be);
        c->h = rd16s(d + off + 4, be);
        if (c->w < 0) c->w = 0;
        if (c->h < 0) c->h = 0;
        c->rle = d + off + 6;
        c->rlelen = len - (off + 6);
    }
    return a;
}

Aseq *aseq_get(int id) {
    Aseq *a;
    u8 *d;
    u32 len;
    for (a = g_aseqs; a; a = a->next)
        if (a->id == id) { a->refs++; return a; }
    d = rsc_read(RT_ASEQ, id, &len);
    if (!d) { LOGI("ASEQ %d not found\n", id); return NULL; }
    a = aseq_parse(id, d, len);
    if (!a) { LOGE("ASEQ %d: bad header\n", id); return NULL; }
    a->next = g_aseqs;
    g_aseqs = a;
    return a;
}

void aseq_release(Aseq *a) {
    Aseq **pp;
    int i;
    if (!a || --a->refs > 0) return;
    for (pp = &g_aseqs; *pp; pp = &(*pp)->next)
        if (*pp == a) { *pp = a->next; break; }
    for (i = 0; i < a->nseqs; i++) free(a->seqs[i].steps);
    free(a->seqs);
    free(a->cels);
    free(a->data);
    free(a);
}

/* Decode a cel into a buffer of w*h u16 (0x100 = transparent). */
static u16 *cel_decode(const AseqCel *c) {
    int n = c->w * c->h, k = 0;
    u16 *buf;
    const u8 *s = c->rle, *e = c->rle + c->rlelen;
    if (n <= 0 || !s) return NULL;
    buf = xmalloc((size_t)n * sizeof(u16));
    while (k < n && s < e) {
        u8 b = *s++;
        if (b == 0xFF) {
            u8 col, cnt;
            if (s + 2 > e) break;
            col = s[0]; cnt = s[1]; s += 2;
            while (cnt-- && k < n) buf[k++] = col;
        } else if (b == 0) {
            u8 cnt;
            if (s >= e) break;
            cnt = *s++;
            while (cnt-- && k < n) buf[k++] = 0x100;
        } else {
            while (b-- && k < n && s < e) buf[k++] = *s++;
        }
    }
    while (k < n) buf[k++] = 0x100;
    return buf;
}

const u8 *g_cel_remap;   /* colour replacement while drawing (anim_ReplaceColorAll), or NULL */

void cel_draw(u8 *dst, int pitch, int dw, int dh, const AseqCel *c, int x, int y, int dir, const ClipRect *clip) {
    const u8 *map = g_cel_remap;
    ClipRect cr = { 0, 0, dw, dh };
    if (!c || !c->rle || c->w <= 0 || c->h <= 0) return;
    if (clip) {
        if (clip->x0 > cr.x0) cr.x0 = clip->x0;
        if (clip->y0 > cr.y0) cr.y0 = clip->y0;
        if (clip->x1 < cr.x1) cr.x1 = clip->x1;
        if (clip->y1 < cr.y1) cr.y1 = clip->y1;
    }
    if (cr.x0 >= cr.x1 || cr.y0 >= cr.y1) return;
    if ((dir & 7) == 0) {
        /* fast path: walk the RLE straight into the destination, one row segment at a time (a run may
           wrap onto the next row); rows below the clip end the walk */
        const int w = c->w, h = c->h;
        const u8 *s = c->rle, *e = c->rle + c->rlelen;
        int row = 0, col = 0;
        if (x >= cr.x1 || y >= cr.y1 || x + w <= cr.x0 || y + h <= cr.y0) return;
        while (row < h && s < e && y + row < cr.y1) {
            u8 b = *s++;
            int cnt, fill = -1;
            const u8 *lit = NULL;
            if (b == 0xFF) {
                if (s + 2 > e) break;
                fill = s[0]; cnt = s[1]; s += 2;
            } else if (b == 0) {
                if (s >= e) break;
                col += *s++;
                if (col >= w) { row += col / w; col %= w; }
                continue;
            } else {
                cnt = b;
                if (cnt > e - s) cnt = (int)(e - s);
                lit = s;
                s += cnt;
            }
            while (cnt > 0 && row < h) {
                int seg = w - col < cnt ? w - col : cnt, py = y + row;
                if (py >= cr.y0 && py < cr.y1) {
                    int a = x + col, z = a + seg;
                    if (a < cr.x0) a = cr.x0;
                    if (z > cr.x1) z = cr.x1;
                    if (a < z) {
                        u8 *d = dst + py * pitch + a;
                        if (fill >= 0) memset(d, map ? map[fill] : fill, (size_t)(z - a));
                        else {
                            const u8 *p = lit + (a - x - col);
                            if (map) { int i; for (i = 0; i < z - a; i++) d[i] = map[p[i]]; }
                            else memcpy(d, p, (size_t)(z - a));
                        }
                    }
                }
                if (lit) lit += seg;
                cnt -= seg;
                col += seg;
                if (col == w) { col = 0; row++; }
            }
        }
    } else {
        u16 *buf = cel_decode(c);
        int ow = (dir & 4) ? c->h : c->w, oh = (dir & 4) ? c->w : c->h, ox, oy;
        if (!buf) return;
        for (oy = 0; oy < oh; oy++) {
            int py = y + oy;
            if (py < cr.y0 || py >= cr.y1) continue;
            for (ox = 0; ox < ow; ox++) {
                int px = x + ox, sx, sy;
                u16 v;
                if (px < cr.x0 || px >= cr.x1) continue;
                sx = ox; sy = oy;
                if (dir & 1) sx = ow - 1 - sx;
                if (dir & 2) sy = oh - 1 - sy;
                if (dir & 4) { int t = sx; sx = sy; sy = ow - 1 - t; }   /* bit 4: turned 90 deg clockwise */
                v = buf[sy * c->w + sx];
                if (v < 0x100) dst[py * pitch + px] = map ? map[v] : (u8)v;
            }
        }
        free(buf);
    }
}

int cel_hit(const AseqCel *c, int px, int py, int dir) {
    int ow, oh, sx, sy, n, k = 0, target;
    const u8 *s, *e;
    if (!c || !c->rle) return 0;
    ow = (dir & 4) ? c->h : c->w;
    oh = (dir & 4) ? c->w : c->h;
    if (px < 0 || py < 0 || px >= ow || py >= oh) return 0;
    sx = px; sy = py;
    if (dir & 1) sx = ow - 1 - sx;
    if (dir & 2) sy = oh - 1 - sy;
    if (dir & 4) { int t = sx; sx = sy; sy = ow - 1 - t; }
    target = sy * c->w + sx;
    n = c->w * c->h;
    s = c->rle; e = c->rle + c->rlelen;
    while (k < n && s < e) {
        u8 b = *s++;
        int run;
        if (b == 0xFF) { if (s + 2 > e) break; run = s[1]; s += 2; if (target < k + run) return 1; }
        else if (b == 0) { if (s >= e) break; run = *s++; if (target < k + run) return 0; }
        else { run = b; s += b; if (target < k + run) return 1; }
        k += run;
    }
    return 0;
}

int rrgb_to_rgb(const u8 *rrgb, u32 len, u8 *out) {
    int i;
    if (len < 1536) return 0;
    for (i = 0; i < 256; i++) {
        out[i * 3 + 0] = rrgb[i * 6 + 0];
        out[i * 3 + 1] = rrgb[i * 6 + 2];
        out[i * 3 + 2] = rrgb[i * 6 + 4];
    }
    return 1;
}
