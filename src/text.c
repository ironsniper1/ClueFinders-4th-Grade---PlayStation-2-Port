/* RText (text trinket) and RSelList (the sign-in name list): RText::RText_2 0042fd96, RText::DrawContent
   00430d0a, text_Layout 00431202; RSelList 004819f8.. */
#include "trinket.h"
#include "font.h"
#include "mps.h"
#include "platform.h"
#include <ctype.h>

static void fill_rect(u8 *fb, int x, int y, int w, int h, u8 c, const ClipRect *clip) {
    int x0 = x, y0 = y, x1 = x + w, y1 = y + h, yy;
    if (clip) {
        if (x0 < clip->x0) x0 = clip->x0;
        if (y0 < clip->y0) y0 = clip->y0;
        if (x1 > clip->x1) x1 = clip->x1;
        if (y1 > clip->y1) y1 = clip->y1;
    }
    for (yy = y0; yy < y1; yy++)
        if (x1 > x0) memset(fb + yy * SCREEN_W + x0, c, (size_t)(x1 - x0));
}

/* ======================= RText ======================= */

typedef struct {
    Trinket t;
    char *text;
    Font *font;
    int color;
    int ax, ay;        /* anchor (+0xdc/+0xe0) */
    int centered;      /* +0xc4: anchor is the centre */
    int autosize;      /* +0xc8: bounds follow the text */
    int wrap;          /* +0xcc */
} RText;

static int text_line_h(Font *f) { return f ? f->ascent + f->descent + f->leading : 12; }

static void rtext_layout(RText *r) {
    Font *f = r->font;
    int w, h;
    if (!r->autosize) return;
    w = font_text_width(f, r->text);
    h = f ? f->ascent + f->descent : 12;
    if (r->centered) { r->t.x = r->ax - w / 2; r->t.y = r->ay - h / 2; }
    else { r->t.x = r->ax; r->t.y = r->ay; }
    r->t.w = w + 2;
    r->t.h = h;
}

static void rtext_draw(Trinket *t, u8 *fb, const ClipRect *clip) {
    RText *r = (RText *)t;
    Font *f = r->font;
    if (!f || !r->text) return;
    if (r->autosize) {
        font_draw(f, fb, SCREEN_W, t->x, t->y + f->ascent, r->text, (u8)r->color, clip);
    } else if (!r->wrap) {
        int w = font_text_width(f, r->text);
        int by = t->y + (t->h + f->ascent - f->descent) / 2;
        font_draw(f, fb, SCREEN_W, t->x + (t->w - w) / 2, by, r->text, (u8)r->color, clip);
    } else {
        /* word-wrap into lines no wider than the box, each centred, block centred vertically */
        char lines[32][256];
        int n = 0, i, lh = text_line_h(f), y;
        const char *p = r->text;
        while (*p && n < 32) {
            char line[256] = "";
            while (*p == ' ') p++;
            while (*p) {
                const char *e = p;
                char trial[256];
                while (*e && *e != ' ') e++;
                snprintf(trial, sizeof trial, "%s%s%.*s", line, line[0] ? " " : "", (int)(e - p), p);
                if (line[0] && font_text_width(f, trial) > t->w) break;
                snprintf(line, sizeof line, "%s", trial);
                p = e;
                while (*p == ' ') p++;
            }
            snprintf(lines[n++], sizeof lines[0], "%s", line);
        }
        y = t->y + t->h / 2 - lh * ((n - 1) / 2);
        if (n % 2 == 0) y -= lh / 2;
        for (i = 0; i < n; i++) {
            int w = font_text_width(f, lines[i]);
            font_draw(f, fb, SCREEN_W, t->x + (t->w - w) / 2, y, lines[i], (u8)r->color, clip);
            y += lh;
        }
    }
}

static void rtext_destroy(Obj *o) {
    RText *r = (RText *)o;
    trinket_destroy(o);
    free(r->text);
    r->text = NULL;
}

static int rtext_set(Obj *o, const char *prop, Msg *m, const char *value) {
    RText *r = (RText *)o;
    (void)m;
    if (!strcmp(prop, "text")) { free(r->text); r->text = xstrdup(value); rtext_layout(r); return 1; }
    if (!strcmp(prop, "colorIndex")) { r->color = atoi(value); return 1; }
    if (!strcmp(prop, "wrap")) { r->wrap = atoi(value); return 1; }
    return 0;
}

static int rtext_get(Obj *o, const char *prop, Msg *m, char *out, int outsz) {
    RText *r = (RText *)o;
    (void)m;
    if (!strcmp(prop, "text")) { out_str(out, outsz, r->text); return 1; }
    if (!strcmp(prop, "colorIndex")) { out_int(out, outsz, r->color); return 1; }
    if (!strcmp(prop, "textWidth")) { out_int(out, outsz, font_text_width(r->font, r->text)); return 1; }
    if (!strcmp(prop, "textHeight")) { out_int(out, outsz, r->font ? r->font->ascent + r->font->descent : 0); return 1; }
    if (!strcmp(prop, "fontAscent")) { out_int(out, outsz, r->font ? r->font->ascent : 0); return 1; }
    if (!strcmp(prop, "fontDescent")) { out_int(out, outsz, r->font ? r->font->descent : 0); return 1; }
    if (!strcmp(prop, "fontLeading")) { out_int(out, outsz, r->font ? r->font->leading : 0); return 1; }
    if (!strcmp(prop, "wrap")) { out_int(out, outsz, r->wrap); return 1; }
    return 0;
}

static int rtext_play(Obj *o, const char *method, Msg *m) {
    RText *r = (RText *)o;
    if (!strcmp(method, "setFont")) {
        const char *a1 = msg_next(m), *a2 = msg_next(m), *a3 = msg_next(m), *a4 = msg_next(m);
        if (!a4[0] && !a3[0]) {
            if (a2[0]) r->color = atoi(a2);
            if (a1[0]) { Font *f = font_get(atoi(a1)); if (f) r->font = f; }
        } else {
            if (a4[0]) r->color = atoi(a4);
            r->font = font_for_truetype(a1, atoi(a2), atoi(a3));
        }
        rtext_layout(r);
        return 1;
    }
    return 0;
}

static const TrinketOps rtext_ops = { rtext_draw, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL };
const ObjClass class_RText = { "RText", &class_OMTrinket, rtext_destroy, rtext_set, rtext_get, rtext_play };

/* RText text color x y mode            (auto-sized; mode 1 = centred on x,y)
   RText text color x y w h [wrap]       (box) */
static Obj *new_RText(Msg *m) {
    const char *text = msg_next(m);
    int color = msg_next_int(m), x = msg_next_int(m), y = msg_next_int(m);
    const char *a5 = msg_next(m), *a6 = msg_next(m), *a7 = msg_next(m);
    RText *r = (RText *)obj_new(&class_RText, sizeof(RText));
    trinket_init(&r->t, &rtext_ops, x, y, 0, 0, 0);
    r->text = xstrdup(text);
    r->color = color;
    r->font = font_default();
    r->ax = x; r->ay = y;
    if (!a6[0]) {
        r->autosize = 1;
        r->centered = atoi(a5);
        rtext_layout(r);
    } else {
        r->t.w = atoi(a5);
        r->t.h = atoi(a6);
        r->wrap = atoi(a7);
    }
    trinket_attach(&r->t);
    return &r->t.obj;
}

/* RText::RText_2 from C (LapTrap's progress title): auto-sized, centred on x,y when 'centered' */
Trinket *rtext_create(const char *text, const char *font, int style, int size, int color, int x, int y, int centered) {
    RText *r = (RText *)obj_new(&class_RText, sizeof(RText));
    trinket_init(&r->t, &rtext_ops, x, y, 0, 0, 0);
    r->text = xstrdup(text);
    r->color = color;
    r->font = font_for_truetype(font, size, style);
    if (!r->font) r->font = font_default();
    r->ax = x; r->ay = y;
    r->autosize = 1;
    r->centered = centered;
    rtext_layout(r);
    trinket_attach(&r->t);
    return &r->t;
}

/* ======================= RSelList ======================= */

#define SL_MAX 99
#define SL_LEN 17

typedef struct {
    Trinket t;
    char entries[SL_MAX + 1][SL_LEN];
    int n;          /* number of entries */
    int top;        /* first visible line */
    int cur;        /* highlighted entry */
    int mode;       /* 0 picked, 1 typed prefix of an existing entry, 2 typed new entry, 3 new entry */
    int valid;
    char edit[SL_LEN];
    int visible;
    int bg, hilite_bg, normal_c, matched_c, selected_c;
    Font *font;
    int notify_deleted;
    char deleted[SL_LEN];
} SelList;

static int sl_line_h(SelList *s) { return text_line_h(s->font); }

static void sl_recenter(SelList *s) {
    s->top = s->cur - s->visible / 2;
    if (s->n - s->visible < s->top) s->top = s->n - s->visible;
    if (s->top < 0) s->top = 0;
}

static void sl_draw(Trinket *t, u8 *fb, const ClipRect *clip) {
    SelList *s = (SelList *)t;
    Font *f = s->font;
    int i, lh = sl_line_h(s), d = f ? f->descent : 0;
    fill_rect(fb, t->x, t->y, t->w, t->h, (u8)s->bg, clip);
    for (i = s->top; i < s->top + s->visible; i++) {
        int base = t->y + (i - s->top + 1) * lh;
        if (i == s->cur) {
            fill_rect(fb, t->x, t->y + d + (i - s->top) * lh, t->w, lh, (u8)s->hilite_bg, clip);
            if (i < s->n) {
                if (s->mode == 0) font_draw(f, fb, SCREEN_W, t->x + 10, base, s->entries[i], (u8)s->selected_c, clip);
                else if (s->mode == 1) {
                    font_draw(f, fb, SCREEN_W, t->x + 10, base, s->entries[i], (u8)s->selected_c, clip);
                    font_draw(f, fb, SCREEN_W, t->x + 10, base, s->edit, (u8)s->matched_c, clip);
                } else font_draw(f, fb, SCREEN_W, t->x + 10, base, s->entries[i], (u8)s->matched_c, clip);
            }
        } else if (i < s->n) {
            font_draw(f, fb, SCREEN_W, t->x + 10, base, s->entries[i], (u8)s->normal_c, clip);
        }
    }
}

static int sl_row_at(SelList *s, int y) {
    int d = s->font ? s->font->descent : 0, lh = sl_line_h(s);
    return lh ? (y - s->t.y - d) / lh : 0;
}

/* RSelList InvokeMouseDownLink / InvokeDblClickLink: a click on a name only highlights it; a double
   click on it reports entrySelected (which starts the game). A click where a name is being typed, or on
   an empty line, is where the player types: consoles open their on-screen keyboard there. */
static void sl_down(Trinket *t, int x, int y) {
    SelList *s = (SelList *)t;
    int row;
    (void)x;
    row = sl_row_at(s, y);
    if ((s->mode == 0 || s->mode == 1) && row >= 0 && row < s->visible && row + s->top < s->n) {
        s->mode = 0;
        s->cur = row + s->top;
        s->edit[0] = 0;
        if (g_win.down_dbl) obj_fire(&t->obj, "entrySelected");
        return;
    }
    plat_text_open();
}

static int sl_add_char(SelList *s, const char *arg) {
    char c = arg[0];
    int len = (int)strlen(s->edit), i, cmp = 1;
    if (len == SL_LEN - 1) return 1;
    if (c == ' ') {
        if (len == 0) return 2;
        if (s->edit[len - 1] == ' ') return 3;
    }
    if (islower((unsigned char)c)) {
        if (len == 0 || s->edit[len - 1] == ' ') c = (char)toupper((unsigned char)c);
        else c = (char)tolower((unsigned char)c);
    }
    s->edit[len] = c;
    s->edit[len + 1] = 0;
    len++;
    if (s->mode < 2) {
        for (i = 0; i < s->n; i++) {
            cmp = strncmp(s->entries[i], s->edit, (size_t)len);
            if (cmp >= 0) break;
        }
        if (s->n < 1 || cmp != 0) {
            int k;
            if (s->n >= SL_MAX) { s->edit[len - 1] = 0; return 4; }
            s->mode = 2;
            s->cur = i;
            for (k = s->n; k > s->cur; k--) memcpy(s->entries[k], s->entries[k - 1], SL_LEN);
            s->n++;
            snprintf(s->entries[s->cur], SL_LEN, "%s", s->edit);
        } else {
            s->mode = 1;
            s->cur = i;
        }
        if (s->cur < s->top || s->top + s->visible <= s->cur) sl_recenter(s);
        s->valid = 1;
        return 0;
    }
    if (s->mode == 2) { snprintf(s->entries[s->cur], SL_LEN, "%s", s->edit); return 0; }
    /* mode 3 */
    snprintf(s->entries[s->cur], SL_LEN, "%s", s->edit);
    for (i = 0; i < s->n && (i == s->cur || strcmp(s->entries[i], s->edit) != 0); i++) {}
    s->valid = i == s->n;
    return 0;
}

static void sl_remove(SelList *s, int at) {
    int k;
    for (k = at; k < s->n - 1; k++) memcpy(s->entries[k], s->entries[k + 1], SL_LEN);
    s->n--;
}

static void sl_delete_char(SelList *s) {
    int len = (int)strlen(s->edit), i;
    if (len) s->edit[--len] = 0;
    if (s->mode == 1) {
        if (len == 0) s->mode = 0;
        else {
            for (s->cur = 0; s->cur < s->n; s->cur++)
                if (strncmp(s->entries[s->cur], s->edit, (size_t)len) == 0) break;
            if (s->cur < s->top || s->top + s->visible <= s->cur) sl_recenter(s);
            s->valid = s->n >= 1;
        }
    } else if (s->mode == 2) {
        if (len == 0) {
            s->mode = 0;
            sl_remove(s, s->cur);
            s->top = 0;
            s->cur = 0;
            s->valid = s->n >= 1;
        } else {
            for (i = 0; i < s->n; i++)
                if (i != s->cur && strncmp(s->entries[i], s->edit, (size_t)len) == 0) break;
            if (i < s->n) {
                s->mode = 1;
                sl_remove(s, s->cur);
                if (s->cur < i) i--;
                s->cur = i;
                if (s->cur < s->top || s->top + s->visible <= s->cur || s->n - s->visible < s->top) sl_recenter(s);
            } else snprintf(s->entries[s->cur], SL_LEN, "%s", s->edit);
            s->valid = 1;
        }
    } else if (s->mode == 3) {
        if (len == 0) {
            s->mode = 0;
            sl_remove(s, s->cur);
            if (s->cur == s->n && s->n > 0) s->cur--;
            if (s->cur < s->top || s->top + s->visible <= s->cur || s->n - s->visible < s->top) sl_recenter(s);
            s->valid = s->n >= 1;
        } else {
            snprintf(s->entries[s->cur], SL_LEN, "%s", s->edit);
            for (i = 0; i < s->n && (i == s->cur || strcmp(s->entries[i], s->edit) != 0); i++) {}
            s->valid = i == s->n;
        }
    }
}

static int sl_play(Obj *o, const char *method, Msg *m) {
    SelList *s = (SelList *)o;
    if (!strcmp(method, "addChar")) { mps_set_result_int(sl_add_char(s, msg_next(m))); return 1; }
    if (!strcmp(method, "deleteChar")) { sl_delete_char(s); return 1; }
    if (!strcmp(method, "addListEntry")) {
        char e[SL_LEN];
        int i, k;
        if (s->n >= SL_MAX) { obj_fire(o, "listFull"); return 1; }
        snprintf(e, sizeof e, "%s", msg_next(m));
        for (i = 0; i < s->n && strcmp(s->entries[i], e) < 0; i++) {}
        for (k = s->n; k > i; k--) memcpy(s->entries[k], s->entries[k - 1], SL_LEN);
        snprintf(s->entries[i], SL_LEN, "%s", e);
        s->n++;
        if (s->mode == 0) s->valid = 1;
        return 1;
    }
    if (!strcmp(method, "deleteEntry")) {
        if (!s->n) return 1;
        if (s->mode == 0 || s->mode == 1) { memcpy(s->deleted, s->entries[s->cur], SL_LEN); s->notify_deleted = 1; }
        else s->notify_deleted = 0;
        sl_remove(s, s->cur);
        s->mode = 0;
        if (s->cur == s->n && s->n > 0) s->cur--;
        if (s->cur < s->top || s->top + s->visible <= s->cur || s->n - s->visible < s->top) sl_recenter(s);
        s->edit[0] = 0;
        s->valid = s->n >= 1;
        return 1;
    }
    if (!strcmp(method, "moveHighlightDown")) {
        if (s->mode == 0 && s->cur < s->n - 1) {
            s->cur++;
            if (s->top + s->visible == s->cur) sl_recenter(s);
            s->edit[0] = 0;
        }
        return 1;
    }
    if (!strcmp(method, "moveHighlightUp")) {
        if (s->mode == 0 && s->cur > 0) {
            s->cur--;
            if (s->cur < s->top) sl_recenter(s);
            s->edit[0] = 0;
        }
        return 1;
    }
    if (!strcmp(method, "scrollListLineDown")) {
        if (s->mode == 0 && s->top < s->n - s->visible) { s->top++; if (s->cur < s->top) s->cur = s->top; }
        return 1;
    }
    if (!strcmp(method, "scrollListLineUp")) {
        if (s->mode == 0 && s->top > 0) { s->top--; if (s->cur >= s->top + s->visible) s->cur = s->top + s->visible - 1; }
        return 1;
    }
    if (!strcmp(method, "scrollListPageDown")) {
        if (s->mode == 0) { s->top += s->visible; if (s->top > s->n - s->visible) s->top = s->n - s->visible; if (s->top < 0) s->top = 0; if (s->cur < s->top) s->cur = s->top; }
        return 1;
    }
    if (!strcmp(method, "scrollListPageUp")) {
        if (s->mode == 0) { s->top -= s->visible; if (s->top < 0) s->top = 0; if (s->cur >= s->top + s->visible) s->cur = s->top + s->visible - 1; }
        return 1;
    }
    if (!strcmp(method, "startNewEntry")) {
        int k;
        if (s->mode == 0) {
            if (s->n >= SL_MAX) { obj_fire(o, "listFull"); return 1; }
            s->mode = 3;
            s->cur = 0;
            for (k = s->n; k > 0; k--) memcpy(s->entries[k], s->entries[k - 1], SL_LEN);
            s->n++;
            s->entries[0][0] = 0;
            s->top = 0;
            s->valid = 0;
        } else if (s->mode == 1) {
            if (s->n >= SL_MAX) { obj_fire(o, "listFull"); return 1; }
            s->mode = 3;
            s->valid = strcmp(s->entries[s->cur], s->edit) != 0;
            for (k = s->n; k > s->cur; k--) memcpy(s->entries[k], s->entries[k - 1], SL_LEN);
            s->n++;
            snprintf(s->entries[s->cur], SL_LEN, "%s", s->edit);
        } else if (s->mode == 2) s->mode = 3;
        plat_text_open();   /* New Player: type the name */
        return 1;
    }
    return 0;
}

static int sl_set(Obj *o, const char *prop, Msg *m, const char *value) {
    SelList *s = (SelList *)o;
    int v = atoi(value);
    (void)m;
    if (!strcmp(prop, "listBackgroundColor")) { s->bg = v; return 1; }
    if (!strcmp(prop, "highlightedBackgroundColor")) { s->hilite_bg = v; return 1; }
    if (!strcmp(prop, "normalTextColor")) { s->normal_c = v; return 1; }
    if (!strcmp(prop, "matchedTextColor")) { s->matched_c = v; return 1; }
    if (!strcmp(prop, "selectedTextColor")) { s->selected_c = v; return 1; }
    if (!strcmp(prop, "textFontID")) { Font *f = font_get(v); if (f) s->font = f; return 1; }
    if (!strcmp(prop, "textFont")) { s->font = font_for_truetype(value, 14, 0); return 1; }
    if (!strcmp(prop, "textSize") || !strcmp(prop, "textStyle")) return 1;
    if (!strcmp(prop, "visibleLines")) { s->visible = v; return 1; }
    if (!strcmp(prop, "currentEntry")) {
        if (s->mode == 0) {
            size_t l = strlen(value);
            for (s->cur = 0; s->cur < s->n; s->cur++) if (!strncmp(s->entries[s->cur], value, l)) break;
            if (s->cur == s->n) s->cur = 0; else sl_recenter(s);
        }
        return 1;
    }
    return 0;
}

static int sl_get(Obj *o, const char *prop, Msg *m, char *out, int outsz) {
    SelList *s = (SelList *)o;
    (void)m;
    if (!strcmp(prop, "currentEntry")) { out_str(out, outsz, s->valid ? s->entries[s->cur] : ""); return 1; }
    if (!strcmp(prop, "entryIsNew")) { out_int(out, outsz, s->mode == 2 || s->mode == 3); return 1; }
    if (!strcmp(prop, "entryIsValid")) { out_int(out, outsz, s->valid); return 1; }
    if (!strcmp(prop, "listIsFull")) { out_int(out, outsz, s->n == SL_MAX); return 1; }
    if (!strcmp(prop, "canAddChar")) { out_int(out, outsz, strlen(s->edit) < SL_LEN - 1); return 1; }
    if (!strcmp(prop, "canDeleteChar")) { out_int(out, outsz, s->mode == 3 || s->edit[0] != 0); return 1; }
    if (!strcmp(prop, "canMoveHighlightDown")) { out_int(out, outsz, s->mode == 0 && s->cur < s->n - 1); return 1; }
    if (!strcmp(prop, "canMoveHighlightUp")) { out_int(out, outsz, s->mode == 0 && s->cur > 0); return 1; }
    if (!strcmp(prop, "canScrollListDown")) { out_int(out, outsz, s->mode == 0 && s->top < s->n - s->visible); return 1; }
    if (!strcmp(prop, "canScrollListUp")) { out_int(out, outsz, s->mode == 0 && s->top > 0); return 1; }
    if (!strcmp(prop, "deletedEntry")) { out_str(out, outsz, s->deleted); return 1; }
    if (!strcmp(prop, "notifyDeleted")) { out_int(out, outsz, s->notify_deleted); return 1; }
    if (!strcmp(prop, "visibleLines")) { out_int(out, outsz, s->visible); return 1; }
    if (!strcmp(prop, "listBackgroundColor")) { out_int(out, outsz, s->bg); return 1; }
    if (!strcmp(prop, "highlightedBackgroundColor")) { out_int(out, outsz, s->hilite_bg); return 1; }
    if (!strcmp(prop, "normalTextColor")) { out_int(out, outsz, s->normal_c); return 1; }
    if (!strcmp(prop, "matchedTextColor")) { out_int(out, outsz, s->matched_c); return 1; }
    if (!strcmp(prop, "selectedTextColor")) { out_int(out, outsz, s->selected_c); return 1; }
    if (!strcmp(prop, "textFontID")) { out_int(out, outsz, s->font ? s->font->id : 0); return 1; }
    return 0;
}

static const TrinketOps sl_ops = { sl_draw, NULL, NULL, sl_down, NULL, NULL, NULL, NULL, NULL };
const ObjClass class_RSelList = { "RSelList", &class_OMTrinket, NULL, sl_set, sl_get, sl_play };

static Obj *new_RSelList(Msg *m) {
    int x = msg_next_int(m), y = msg_next_int(m), w = msg_next_int(m), h = msg_next_int(m);
    SelList *s = (SelList *)obj_new(&class_RSelList, sizeof(SelList));
    trinket_init(&s->t, &sl_ops, x, y, w, h, 0);
    s->hilite_bg = 3; s->bg = 0; s->matched_c = 1; s->normal_c = 3; s->selected_c = 4;
    s->font = font_default();
    s->visible = 3;
    trinket_attach(&s->t);
    return &s->t.obj;
}

void text_register(void) {
    class_register("RText", new_RText);
    class_register("RSelList", new_RSelList);
}
