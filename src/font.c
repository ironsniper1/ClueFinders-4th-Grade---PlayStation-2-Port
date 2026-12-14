#include "font.h"
#include "rsc.h"

static Font *g_fonts;

static Font *font_parse(int id, u8 *d, u32 len) {
    Font *f;
    int n, k;
    u32 strike_len, loc_off, ow_off;
    if (len < 26) return NULL;
    f = xcalloc(1, sizeof *f);
    f->id = id;
    f->data = d;
    f->first = (s16)rd16le(d + 2);
    f->last = (s16)rd16le(d + 4);
    f->kern_max = (s16)rd16le(d + 8);
    f->rect_w = (s16)rd16le(d + 12);
    f->rect_h = (s16)rd16le(d + 14);
    f->ascent = (s16)rd16le(d + 18);
    f->descent = (s16)rd16le(d + 20);
    f->leading = (s16)rd16le(d + 22);
    f->row_bytes = (s16)rd16le(d + 24) * 2;
    n = f->last - f->first + 3;
    strike_len = (u32)(f->row_bytes * f->rect_h);
    loc_off = 26 + strike_len;
    ow_off = loc_off + (u32)n * 2;
    if (n <= 0 || ow_off + (u32)n * 2 > len) { free(f); return NULL; }
    f->strike = d + 26;
    f->loc = xmalloc((size_t)n * sizeof(u16));
    f->ow = xmalloc((size_t)n * sizeof(u16));
    for (k = 0; k < n; k++) {
        f->loc[k] = rd16le(d + loc_off + k * 2);
        f->ow[k] = rd16be(d + ow_off + k * 2);
    }
    return f;
}

Font *font_get(int id) {
    Font *f;
    u8 *d;
    u32 len;
    for (f = g_fonts; f; f = f->next)
        if (f->id == id) return f;
    d = rsc_read(RT_NFNT, id, &len);
    if (!d) {
        /* font.rsc may not be cached yet: load it directly */
        if (!rsc_find_archive("font.rsc") && rsc_load_archive("font.rsc", 1)) d = rsc_read(RT_NFNT, id, &len);
        if (!d) { LOGI("NFNT %d not found\n", id); return NULL; }
    }
    f = font_parse(id, d, len);
    if (!f) { free(d); return NULL; }
    f->next = g_fonts;
    g_fonts = f;
    return f;
}

Font *font_default(void) {
    Font *f = font_get(20);
    return f ? f : font_get(10);
}

Font *font_for_truetype(const char *name, int size, int style) {
    (void)name; (void)style;
    if (size <= 12) return font_get(10);
    if (size <= 14) return font_get(20);
    if (size <= 18) return font_get(21);
    return font_get(21);
}

static int glyph_index(Font *f, unsigned char c) {
    int n = f->last - f->first + 1;
    int i = (int)c - f->first;
    if (i < 0 || i >= n || f->ow[i] == 0xFFFF) i = n; /* the missing-glyph box */
    return i;
}

int font_char_width(Font *f, unsigned char c) {
    int i;
    if (!f) return 0;
    i = glyph_index(f, c);
    return f->ow[i] == 0xFFFF ? 0 : (f->ow[i] & 0xFF);
}

int font_text_width(Font *f, const char *s) {
    int w = 0;
    if (!f) return 0;
    while (*s) w += font_char_width(f, (unsigned char)*s++);
    return w;
}

void font_draw(Font *f, u8 *fb, int pitch, int x, int y, const char *s, u8 color, const ClipRect *clip) {
    int pen = x, top;
    ClipRect cr = { 0, 0, SCREEN_W, SCREEN_H };
    if (!f) return;
    if (clip) cr = *clip;
    top = y - f->ascent;
    for (; *s; s++) {
        int i = glyph_index(f, (unsigned char)*s), gx, gy, x0, x1;
        u16 ow = f->ow[i];
        if (ow == 0xFFFF) continue;
        x0 = f->loc[i];
        x1 = f->loc[i + 1];
        for (gy = 0; gy < f->rect_h; gy++) {
            int py = top + gy;
            const u8 *row = f->strike + gy * f->row_bytes;
            if (py < cr.y0 || py >= cr.y1) continue;
            for (gx = x0; gx < x1; gx++) {
                int px = pen + f->kern_max + (ow >> 8) + (gx - x0);
                if (px < cr.x0 || px >= cr.x1) continue;
                if (row[gx >> 3] & (0x80 >> (gx & 7))) fb[py * pitch + px] = color;
            }
        }
        pen += ow & 0xFF;
    }
}
