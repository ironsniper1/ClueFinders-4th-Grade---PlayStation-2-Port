#include "trinket.h"
#include "rsc.h"
#include "mps.h"
#include "platform.h"

Window g_win;

const ObjClass class_OMTrinket = { "OMTrinket", NULL, trinket_destroy, trinket_set, trinket_get, trinket_play };

void win_init(void) {
    memset(&g_win, 0, sizeof g_win);
    memset(g_win.bg, 255, sizeof g_win.bg);
    g_win.min_z = -0x8000;
    /* grey ramp until a palette is loaded */
    {
        int i;
        for (i = 0; i < 256; i++) g_win.pal[i * 3] = g_win.pal[i * 3 + 1] = g_win.pal[i * 3 + 2] = (u8)(255 - i);
        memcpy(g_win.scene_pal, g_win.pal, 768);
    }
    g_win.dblclicks = 0;
}

void trinket_init(Trinket *t, const TrinketOps *ops, int x, int y, int w, int h, int z) {
    t->ops = ops;
    t->x = x; t->y = y; t->w = w; t->h = h;
    t->z = z;
    t->visible = 1;
    t->touchy = 1;
}

void trinket_attach(Trinket *t) {
    Trinket *p;
    if (t->in_window) return;
    t->in_window = 1;
    /* insert after every trinket with z <= t->z, so a new trinket goes on top of its z level */
    if (!g_win.head || g_win.head->z > t->z) {
        t->zprev = NULL; t->znext = g_win.head;
        if (g_win.head) g_win.head->zprev = t;
        g_win.head = t;
        return;
    }
    for (p = g_win.head; p->znext && p->znext->z <= t->z; p = p->znext) {}
    t->zprev = p; t->znext = p->znext;
    if (p->znext) p->znext->zprev = t;
    p->znext = t;
}

void trinket_detach(Trinket *t) {
    if (!t->in_window) return;
    if (t->zprev) t->zprev->znext = t->znext; else g_win.head = t->znext;
    if (t->znext) t->znext->zprev = t->zprev;
    t->zprev = t->znext = NULL;
    t->in_window = 0;
    if (g_win.captured == t) g_win.captured = NULL;
    if (g_win.hover == t) g_win.hover = NULL;
    if (g_win.focus == t) g_win.focus = NULL;
}

void win_clear_trinkets(void) {
    while (g_win.head) trinket_detach(g_win.head);
}

void trinket_set_z(Trinket *t, int z) {
    if (z > 0x7FFC) z = 0x7FFC;
    t->z = z;
    if (t->in_window) {
        /* re-sort only: a trinket being dragged keeps the mouse (pickedUp handlers raise the z) */
        Trinket *cap = g_win.captured, *hov = g_win.hover, *foc = g_win.focus;
        trinket_detach(t);
        trinket_attach(t);
        g_win.captured = cap; g_win.hover = hov; g_win.focus = foc;
    }
    if (t->ops && t->ops->on_z) t->ops->on_z(t, z);
}

void trinket_set_visible(Trinket *t, int v) {
    t->visible = v ? 1 : 0;
    if (!v && g_win.hover == t) g_win.hover = NULL;
    if (t->ops && t->ops->on_visible) t->ops->on_visible(t, t->visible);
}

void trinket_offset(Trinket *t, int dx, int dy) {
    if (!dx && !dy) return;
    t->x += dx; t->y += dy;
    if (t->ops && t->ops->on_offset) t->ops->on_offset(t, dx, dy);
}

void trinket_move_to(Trinket *t, int x, int y) { trinket_offset(t, x - t->x, y - t->y); }

int trinket_intersects(Trinket *a, Trinket *b) {
    return a->x < b->x + b->w && b->x < a->x + a->w && a->y < b->y + b->h && b->y < a->y + a->h;
}

void trinket_stamp(Trinket *t) {
    ClipRect full = { 0, 0, SCREEN_W, SCREEN_H };
    if (t->ops && t->ops->draw) t->ops->draw(t, g_win.bg, &full);
    t->stamped = 1;
    trinket_set_visible(t, 0);
}

void trinket_destroy(Obj *o) {
    Trinket *t = (Trinket *)o;
    trinket_detach(t);
}

int trinket_set(Obj *o, const char *prop, Msg *m, const char *value) {
    Trinket *t = (Trinket *)o;
    int v = atoi(value);
    if (!strcmp(prop, "x")) { trinket_move_to(t, v, t->y); return 1; }
    if (!strcmp(prop, "y")) { trinket_move_to(t, t->x, v); return 1; }
    if (!strcmp(prop, "z")) { trinket_set_z(t, v); return 1; }
    if (!strcmp(prop, "visible")) { trinket_set_visible(t, v); return 1; }
    if (!strcmp(prop, "touchy") || !strcmp(prop, "enabled")) { t->touchy = v ? 1 : 0; return 1; }
    if (!strcmp(prop, "movable") || !strcmp(prop, "moveable")) { t->movable = v ? 1 : 0; return 1; }
    (void)m;
    return 0;
}

int trinket_get(Obj *o, const char *prop, Msg *m, char *out, int outsz) {
    Trinket *t = (Trinket *)o;
    (void)m;
    if (!strcmp(prop, "x")) { out_int(out, outsz, t->x); return 1; }
    if (!strcmp(prop, "y")) { out_int(out, outsz, t->y); return 1; }
    if (!strcmp(prop, "z")) { out_int(out, outsz, t->z); return 1; }
    if (!strcmp(prop, "visible")) { out_int(out, outsz, t->visible); return 1; }
    if (!strcmp(prop, "touchy") || !strcmp(prop, "enabled")) { out_int(out, outsz, t->touchy); return 1; }
    if (!strcmp(prop, "movable") || !strcmp(prop, "moveable")) { out_int(out, outsz, t->movable); return 1; }
    if (!strcmp(prop, "width")) { out_int(out, outsz, t->w); return 1; }
    if (!strcmp(prop, "height")) { out_int(out, outsz, t->h); return 1; }
    return 0;
}

int trinket_play(Obj *o, const char *method, Msg *m) {
    Trinket *t = (Trinket *)o;
    if (!strcmp(method, "place")) { int x = msg_next_int(m), y = msg_next_int(m); trinket_move_to(t, x, y); return 1; }
    if (!strcmp(method, "offset")) { int dx = msg_next_int(m), dy = msg_next_int(m); trinket_offset(t, dx, dy); return 1; }
    if (!strcmp(method, "show")) { trinket_set_visible(t, 1); return 1; }
    if (!strcmp(method, "hide")) { trinket_set_visible(t, 0); return 1; }
    if (!strcmp(method, "stamp")) { trinket_stamp(t); return 1; }
    if (!strcmp(method, "unstamp")) { t->stamped = 0; trinket_set_visible(t, 1); return 1; }
    if (!strcmp(method, "setAOCursor")) { t->cursor_up = msg_next_int(m); t->cursor_down = msg_next_int(m); return 1; }
    return 0;
}

/* ---------- background and palette ---------- */

void win_set_palette_id(int pal_id) {
    u32 len;
    u8 *rr = rsc_read(RT_RRGB, pal_id, &len);
    if (!rr) { LOGI("palette %d not found\n", pal_id); return; }
    rrgb_to_rgb(rr, len, g_win.pal);
    memcpy(g_win.scene_pal, g_win.pal, 768);
    free(rr);
}

void win_set_background(int aseq_id, int pal_id) {
    Aseq *a = aseq_get(aseq_id);
    memset(g_win.bg, 255, sizeof g_win.bg);
    g_win.have_bg = 0;
    g_win.bg_id = aseq_id;
    if (a) {
        if (a->nseqs > 0 && a->seqs[0].nsteps > 0) {
            int j;
            for (j = 0; j < a->seqs[0].nsteps; j++) {
                AseqStep *st = &a->seqs[0].steps[j];
                if (st->cel >= 0 && st->cel < a->ncels) {
                    cel_draw(g_win.bg, SCREEN_W, SCREEN_W, SCREEN_H, &a->cels[st->cel], a->seqs[0].regX + st->x, a->seqs[0].regY + st->y, 0, NULL);
                    break;
                }
            }
        } else if (a->ncels > 0) {
            cel_draw(g_win.bg, SCREEN_W, SCREEN_W, SCREEN_H, &a->cels[0], 0, 0, 0, NULL);
        }
        g_win.have_bg = 1;
        aseq_release(a);
    }
    win_set_palette_id(pal_id);
}

/* ---------- frame ---------- */

void win_tick(u32 now) {
    Trinket *t, *n;
    for (t = g_win.head; t; t = n) {
        n = t->znext;
        if (t->ops && t->ops->tick && !t->obj.dead) t->ops->tick(t, now);
    }
}

extern int g_movies_playing;
int movie_is_playing(const Trinket *t);

void win_render(void) {
    Trinket *t;
    ClipRect full = { 0, 0, SCREEN_W, SCREEN_H };
    if (g_win.blackout) {   /* the darkest colour of the palette on screen (it may change while black) */
        int i, best = 0, bd = 1 << 30;
        for (i = 0; i < 256; i++) {
            int d = g_win.pal[i * 3] + g_win.pal[i * 3 + 1] + g_win.pal[i * 3 + 2];
            if (d < bd) { bd = d; best = i; }
        }
        memset(g_win.fb, best, sizeof g_win.fb);
        /* a movie blits straight to the screen in the original, black or not (a scene's setup may start one
           before its EndTransition runs) */
        if (g_movies_playing)
            for (t = g_win.head; t; t = t->znext)
                if (t->visible && !t->obj.dead && movie_is_playing(t)) t->ops->draw(t, g_win.fb, &full);
        return;
    }
    if (g_win.frozen) return;
    memcpy(g_win.fb, g_win.bg, sizeof g_win.fb);
    for (t = g_win.head; t; t = t->znext)
        if (t->visible && !t->obj.dead && t->z >= g_win.min_z && t->ops && t->ops->draw) t->ops->draw(t, g_win.fb, &full);
    /* a playing movie is drawn straight to the screen in the original, over every trinket (movie.c) */
    if (g_movies_playing)
        for (t = g_win.head; t; t = t->znext)
            if (t->visible && !t->obj.dead && movie_is_playing(t)) t->ops->draw(t, g_win.fb, &full);
}

/* ---------- input ---------- */

static int trinket_hit(Trinket *t, int x, int y) {
    if (t->ops && t->ops->hit) return t->ops->hit(t, x, y);
    return x >= t->x && x < t->x + t->w && y >= t->y && y < t->y + t->h;
}

Trinket *win_trinket_at(int x, int y) {
    Trinket *t, *last = NULL;
    for (t = g_win.head; t; t = t->znext) last = t;
    for (t = last; t; t = t->zprev)
        if (t->touchy && t->visible && !t->obj.dead && t->z >= g_win.min_z && !(t->suppress & 2) && trinket_hit(t, x, y)) return t;
    return NULL;
}

extern void scene_background_clicked(void);

static void update_hover(int x, int y) {
    Trinket *t = g_win.captured ? g_win.captured : win_trinket_at(x, y);
    if (t != g_win.hover) {
        Trinket *old = g_win.hover;
        g_win.hover = t;
        if (old && !old->obj.dead) obj_fire(&old->obj, "flyOff");
        if (t && !t->obj.dead) obj_fire(&t->obj, "flyOn");
    }
}

void win_mouse(int ev, int x, int y, u32 now) {
    Trinket *t;
    g_win.mouse_x = x; g_win.mouse_y = y;
    if (ev == EV_MOUSEDOWN) {
        int dbl = g_win.dblclicks && now - g_win.last_click_time < 400 &&
                  abs(x - g_win.last_click_x) < 4 && abs(y - g_win.last_click_y) < 4;
        g_win.last_click_time = now; g_win.last_click_x = x; g_win.last_click_y = y;
        t = win_trinket_at(x, y);
        if (t) {
            g_win.captured = t;
            g_win.last_mx = x; g_win.last_my = y;
            if (dbl) obj_fire(&t->obj, "dblClick");
            if (!(t->suppress & 1)) obj_fire(&t->obj, "mouseDown");
            g_win.down_dbl = dbl;
            if (!t->obj.dead && t->ops && t->ops->on_down) t->ops->on_down(t, x, y);
            g_win.down_dbl = 0;
        } else {
            scene_background_clicked();
        }
    } else if (ev == EV_MOUSEMOVE) {
        t = g_win.captured;
        if (t && !t->obj.dead) {
            /* multi_OnDragMove: move first, then the mouse-move link sees the new position */
            if (t->movable) trinket_offset(t, x - g_win.last_mx, y - g_win.last_my);
            if (!t->obj.dead && t->ops && t->ops->on_move) t->ops->on_move(t, x, y);
        }
        g_win.last_mx = x; g_win.last_my = y;
        update_hover(x, y);
    } else if (ev == EV_MOUSEUP) {
        t = g_win.captured;
        g_win.captured = NULL;
        if (t && !t->obj.dead) {
            if (t->movable) trinket_offset(t, x - g_win.last_mx, y - g_win.last_my);
            if (!(t->suppress & 1)) obj_fire(&t->obj, "mouseUp");
            if (!t->obj.dead && t->ops && t->ops->on_up) t->ops->on_up(t, x, y);
        }
        update_hover(x, y);
    }
}
