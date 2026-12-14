/* The game's mouse cursors (cursor_LoadAnimated / OMAnimCursor): ASEQ resources 25..38 drawn at the mouse,
   offset by each cursor's hotspot (table at 0x4A41B4 in 4THADV32.EXE). The cursor shown is the one of the
   trinket under the mouse (setAOCursor up down: 'up' on hover, 'down' while pressed), else its class
   default from app_CreateMainWindows, else the window's normal arrow (25). Hidden while a movie plays
   (RSmackerMovie::play_start hides it, play_stop shows it again). */
#include "trinket.h"
#include "platform.h"

enum { CUR_NORMAL = 25, CUR_HOT = 26, CUR_FINGER = 27, CUR_OPEN_HAND = 28, CUR_CLOSED_HAND = 29, CUR_FIRST = 25, CUR_LAST = 38 };

static const struct { int x, y; } g_hotspot[CUR_LAST - CUR_FIRST + 1] = {
    { 1, 2 }, { 1, 1 }, { 7, 1 }, { 14, 5 }, { 14, 11 },               /* 25 normal .. 29 closed hand */
    { 16, 1 }, { 30, 13 }, { 1, 13 }, { 17, 31 },                       /* 30 N, 31 E, 32 W, 33 S */
    { 3, 1 }, { 28, 1 }, { 1, 28 }, { 30, 28 },                         /* 34 NW, 35 NE, 36 SW, 37 SE */
    { 15, 15 }                                                          /* 38 hourglass */
};

static Aseq *g_cur[CUR_LAST - CUR_FIRST + 1];
static u32 g_cur_retry[CUR_LAST - CUR_FIRST + 1];
extern int g_movies_playing;   /* movie.c */

/* The cursor cels are drawn in the Windows static colours (index 2 dark green, 250 green, 255 white...):
   under Windows' 256-colour mode slots 0-9 and 246-255 always hold these, whatever the scene's palette
   says. Here the scene palette fills every slot, so each static colour is mapped to the nearest colour of
   the palette on screen. */
static const u8 g_static_rgb[20][3] = {
    { 0, 0, 0 }, { 128, 0, 0 }, { 0, 128, 0 }, { 128, 128, 0 }, { 0, 0, 128 },
    { 128, 0, 128 }, { 0, 128, 128 }, { 192, 192, 192 }, { 192, 220, 192 }, { 166, 202, 240 },
    { 255, 251, 240 }, { 160, 160, 164 }, { 128, 128, 128 }, { 255, 0, 0 }, { 0, 255, 0 },
    { 255, 255, 0 }, { 0, 0, 255 }, { 255, 0, 255 }, { 0, 255, 255 }, { 255, 255, 255 }
};
static u8 g_remap[256];
static u8 g_remap_pal[768];
static int g_remap_ok;

static void remap_update(const u8 *pal) {
    int i, k;
    if (g_remap_ok && !memcmp(pal, g_remap_pal, 768)) return;
    memcpy(g_remap_pal, pal, 768);
    g_remap_ok = 1;
    for (i = 0; i < 256; i++) g_remap[i] = (u8)i;
    for (k = 0; k < 20; k++) {
        int slot = k < 10 ? k : 236 + k, best = slot, bd = 1 << 30;
        for (i = 0; i < 256; i++) {
            int dr = pal[i * 3] - g_static_rgb[k][0], dg = pal[i * 3 + 1] - g_static_rgb[k][1], db = pal[i * 3 + 2] - g_static_rgb[k][2];
            int d = dr * dr + dg * dg + db * db;
            if (d < bd) { bd = d; best = i; }
        }
        g_remap[slot] = (u8)best;
    }
}

/* draw a cel with its colours remapped: drawn twice into scratch buffers to find its transparent pixels */
static void cel_draw_remapped(u8 *dst, const AseqCel *c, int x, int y) {
    static u8 b0[64 * 64], b1[64 * 64];
    ClipRect cl = { 0, 0, 64, 64 };
    int w = c->w < 64 ? c->w : 64, h = c->h < 64 ? c->h : 64, px, py;
    memset(b0, 0, sizeof b0);
    memset(b1, 1, sizeof b1);
    cel_draw(b0, 64, 64, 64, c, 0, 0, 0, &cl);
    cel_draw(b1, 64, 64, 64, c, 0, 0, 0, &cl);
    for (py = 0; py < h; py++) {
        int sy = y + py;
        if (sy < 0 || sy >= SCREEN_H) continue;
        for (px = 0; px < w; px++) {
            int sx = x + px, k = py * 64 + px;
            if (sx < 0 || sx >= SCREEN_W || b0[k] != b1[k]) continue;
            dst[sy * SCREEN_W + sx] = g_remap[b0[k]];
        }
    }
}

static Aseq *cursor_aseq(int id, u32 now) {
    int i = id - CUR_FIRST;
    if (i < 0 || i > CUR_LAST - CUR_FIRST) return NULL;
    if (!g_cur[i] && (g_cur_retry[i] == 0 || (s32)(now - g_cur_retry[i]) >= 0)) {
        g_cur[i] = aseq_get(id);   /* kept for the whole run: the cursors are small */
        if (!g_cur[i]) g_cur_retry[i] = now + 1000;   /* its archive may not be loaded yet */
        else if (g_cur[i]->nseqs < 1 || g_cur[i]->ncels < 1) { aseq_release(g_cur[i]); g_cur[i] = NULL; g_cur_retry[i] = now + 1000; }
    }
    return g_cur[i];
}

static int class_default(const Trinket *t, int pressed) {
    const ObjClass *c;
    for (c = t->obj.cls; c; c = c->base) {
        if (!strcmp(c->name, "RPButton") || !strcmp(c->name, "RCharacter")) return CUR_HOT;
        if (!strcmp(c->name, "RAnswer") || !strcmp(c->name, "RTrigger")) return pressed ? CUR_CLOSED_HAND : CUR_OPEN_HAND;
    }
    return 0;
}

static int cursor_for(const Trinket *t, int pressed) {
    int id = 0;
    for (; t && !id; t = t->owner) {   /* a part of a multi-part object uses its owner's cursor */
        if (t->obj.dead) break;
        id = pressed ? t->cursor_down : t->cursor_up;
        if (!id && pressed) id = t->cursor_up;
        if (!id) id = class_default(t, pressed);
    }
    if (!id) id = g_win.cursor_id;
    if (id < CUR_FIRST || id > CUR_LAST) id = CUR_NORMAL;
    return id;
}

/* the cel of a cursor's sequence 0 shown at 'now' (animated cursors such as the hourglass cycle) */
static const AseqStep *cursor_step(const Aseq *a, u32 now) {
    const AseqSeq *s = &a->seqs[0];
    int i, n = 0, k;
    for (i = 0; i < s->nsteps; i++) if (s->steps[i].cel >= 0 && s->steps[i].cel < a->ncels) n++;
    if (n == 0) return NULL;
    k = a->fps > 0 ? (int)((now / (u32)(1000 / a->fps)) % (u32)n) : 0;
    for (i = 0; i < s->nsteps; i++)
        if (s->steps[i].cel >= 0 && s->steps[i].cel < a->ncels && k-- == 0) return &s->steps[i];
    return NULL;
}

/* What the cursor covers in g_win.fb (saved by cursor_compose, put back by cursor_restore after the frame is
   presented, so a frozen or black screen does not keep old cursors) */
static u8 g_under[64 * 64];
static int g_under_x = -1, g_under_y, g_under_w, g_under_h;

void cursor_restore(void) {
    int y;
    if (g_under_x < 0) return;
    for (y = 0; y < g_under_h; y++)
        memcpy(g_win.fb + (g_under_y + y) * SCREEN_W + g_under_x, g_under + y * 64, (size_t)g_under_w);
    g_under_x = -1;
}

static void under_save(int x, int y) {
    int x1 = x + 64, y1 = y + 64, row;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x1 > SCREEN_W) x1 = SCREEN_W;
    if (y1 > SCREEN_H) y1 = SCREEN_H;
    if (x >= x1 || y >= y1) return;
    g_under_x = x; g_under_y = y; g_under_w = x1 - x; g_under_h = y1 - y;
    for (row = 0; row < g_under_h; row++)
        memcpy(g_under + row * 64, g_win.fb + (y + row) * SCREEN_W + x, (size_t)g_under_w);
}

/* The frame to show: g_win.fb with the cursor drawn into it (cursor_restore takes it out again). */
const u8 *cursor_compose(u32 now) {
    const Trinket *t;
    const AseqStep *st;
    const Aseq *a;
    int id, pressed;
    if (g_movies_playing > 0) { plat_cursor_drawn(1); return g_win.fb; }   /* hidden over cutscenes */
    pressed = g_win.captured != NULL;
    t = pressed ? g_win.captured : win_trinket_at(g_win.mouse_x, g_win.mouse_y);
    id = g_win.busy ? CUR_LAST : cursor_for(t, pressed);   /* 38: the hourglass during a transition */
    a = cursor_aseq(id, now);
    if (!a && id != CUR_NORMAL) { id = CUR_NORMAL; a = cursor_aseq(id, now); }
    st = a ? cursor_step(a, now) : NULL;
    {
        static int last_id = -1;
        if (id != last_id) {
            last_id = id;
            LOGI("cursor: %d (%s)%s\n", id, t ? t->obj.cls->name : "-", st ? "" : " missing");
        }
    }
    if (!st) { plat_cursor_drawn(0); return g_win.fb; }   /* no cursor graphics: the platform's arrow */
    cursor_restore();
    {
        const AseqStep *s0 = &a->seqs[0].steps[0];
        int ox = st->x - (s0->cel >= 0 ? s0->x : st->x), oy = st->y - (s0->cel >= 0 ? s0->y : st->y);
        int cx = g_win.mouse_x - g_hotspot[id - CUR_FIRST].x + ox, cy = g_win.mouse_y - g_hotspot[id - CUR_FIRST].y + oy;
        remap_update(g_win.pal);
        under_save(cx, cy);
        cel_draw_remapped(g_win.fb, &a->cels[st->cel], cx, cy);
    }
    plat_cursor_drawn(1);
    return g_win.fb;
}
