/* The worksheet puzzles (notes\PUZZLES.md): RPuzzle, the draggable answers (RAnswer: RGraphicTextAnswer,
   RGraphicAnswer) and the containers they are dropped into (RContainer: RHorizontalValueContainer, ...).

   RPuzzle 0043faab, puzzle_OnAnswerDropped 004400ce, puzzle_FindBestContainer 004402b7;
   RAnswer 0041bbad (ReturnHome 0041c174, SnapIntoPlace 0041c451, answer_GetDropRect 0041c0c3);
   RContainer 00422a99; RHorizontalValueContainer 0042de79 (AddAnswer 0042dfc5, AcceptsAnswer 0042e37b);
   RGraphicTextAnswer 0042add9; RGraphicAnswer 0042a1f5. */
#include "puzzle.h"
#include "anim.h"
#include "font.h"
#include "sound.h"
#include "mps.h"

/* ======================= sounds ======================= */

static void psnd(int id) { if (id > 0) snd_play(id, 0, 100, NULL, NULL); }

/* ======================= RAnswer ======================= */

static int answer_set(Obj *o, const char *prop, Msg *m, const char *value);
static int answer_get(Obj *o, const char *prop, Msg *m, char *out, int outsz);
const ObjClass class_RAnswer = { "RAnswer", &class_OMMultiTrinket, multi_destroy, answer_set, answer_get, multi_play };

/* answer_GetDropRect: the bounds inset by the extra* margins */
void answer_drop_rect(Answer *a, int *x0, int *y0, int *x1, int *y1) {
    multi_recalc_bounds(&a->m);
    *x0 = a->m.t.x + a->extra_l;
    *y0 = a->m.t.y + a->extra_t;
    *x1 = a->m.t.x + a->m.t.w - a->extra_r;
    *y1 = a->m.t.y + a->m.t.h - a->extra_b;
}

static int answer_live(const Answer *a) { return a && !a->m.t.obj.dead; }
static int container_live(const Container *c) { return c && !c->m.t.obj.dead; }
static int puzzle_live(const Puzzle *p) { return p && !p->obj.dead; }

void answer_move_to(Answer *a, int x, int y) {
    multi_recalc_bounds(&a->m);
    trinket_offset(&a->m.t, x - a->m.t.x, y - a->m.t.y);
}

static void psnd(int id);

/* RAnswer::SnapIntoPlace 0041c451: the drop rect centred in (x0,y0)-(x1,y1), then the snap sound */
void answer_snap_into(Answer *a, int x0, int y0, int x1, int y1) {
    int dx0, dy0, dx1, dy1;
    answer_drop_rect(a, &dx0, &dy0, &dx1, &dy1);
    answer_move_to(a, x0 + (x1 - x0 - (dx1 - dx0)) / 2 - a->extra_l, y0 + (y1 - y0 - (dy1 - dy0)) / 2 - a->extra_t);
    psnd(a->snap_sound);
}

/* ReturnHome: back to the home position and z, unless the answer is in a container */
void answer_return_home(Answer *a) {
    if (a->container) return;
    answer_move_to(a, a->home_x, a->home_y);
    trinket_set_z(&a->m.t, a->home_z);
    psnd(a->gohome_sound);
}

static void answer_set_enabled(Answer *a, int on) {
    a->m.t.movable = on ? 1 : 0;
    a->m.t.touchy = on ? 1 : 0;
}

/* take the answer out of its container (pick up, removeAnswerFromContainer) */
void answer_leave_container(Answer *a) {
    Container *c = a->container;
    int i;
    a->in_dropped_container = 0;
    if (!c) return;
    a->container = NULL;
    if (!container_live(c)) return;
    for (i = 0; i < c->n; i++)
        if (c->ans[i] == a) { memmove(&c->ans[i], &c->ans[i + 1], (size_t)(c->n - i - 1) * sizeof c->ans[0]); c->n--; break; }
    if (c->cops->removed) c->cops->removed(c, a);
    obj_fire(&a->m.t.obj, "removedFromContainer");
    if (container_live(c)) obj_fire(&c->m.t.obj, "answerRemoved");
}

/* RContainer::AddAnswer (base part): list it, then the script events */
static void container_list_answer(Container *c, Answer *a) {
    if (c->n < PZ_MAX) c->ans[c->n++] = a;
    a->container = c;
    a->in_dropped_container = 0;
}

void container_put(Container *c, Answer *a) {
    if (a->container == c) return;
    if (a->container) answer_leave_container(a);
    c->cops->add(c, a);
    if (c->lock && c->cops->solved(c)) { int i; for (i = 0; i < c->n; i++) answer_set_enabled(c->ans[i], 0); }
    if (answer_live(a)) obj_fire(&a->m.t.obj, "addedToContainer");
    if (container_live(c)) obj_fire(&c->m.t.obj, "answerPlaced");
}

static Container *puzzle_best_container(Puzzle *p, Answer *a) {
    Container *best = NULL;
    int i, best_score = 0;
    for (i = 0; i < p->ncont; i++) {
        Container *c = p->cont[i];
        int score = 0;
        if (!container_live(c)) continue;
        if (c->cops->accepts(c, a, &score) && score > best_score) { best = c; best_score = score; }
    }
    return best;
}

static int puzzle_all_solved(Puzzle *p) {
    int i;
    for (i = 0; i < p->ncont; i++) if (container_live(p->cont[i]) && !p->cont[i]->cops->solved(p->cont[i])) return 0;
    return 1;
}
static int puzzle_all_full(Puzzle *p) {
    int i;
    for (i = 0; i < p->ncont; i++) if (container_live(p->cont[i]) && !p->cont[i]->cops->full(p->cont[i])) return 0;
    return 1;
}
static int puzzle_all_used(Puzzle *p) {
    int i;
    for (i = 0; i < p->nans; i++) if (answer_live(p->ans[i]) && !p->ans[i]->container) return 0;
    return 1;
}

/* while dragging (puzzle_FindBestContainer): the container the answer would go into gets answerFlyOn, the one
   it leaves answerFlyOff; the container under it keeps tracking it (RFabricContainer) */
static void puzzle_track(Puzzle *p, Answer *a) {
    Container *c = puzzle_best_container(p, a);
    if (c == p->hilite) {
        if (container_live(c) && c->cops->track) c->cops->track(c, a);
        return;
    }
    if (container_live(p->hilite)) {
        Container *old = p->hilite;
        old->hilited = 0;
        if (old->cops->flyoff) old->cops->flyoff(old, a);
        obj_fire(&old->m.t.obj, "answerFlyOff");
    }
    p->hilite = c;
    if (c) {
        c->hilited = 1;
        if (c->cops->flyon) c->cops->flyon(c, a);
        obj_fire(&c->m.t.obj, "answerFlyOn");
    }
}

/* puzzle_OnAnswerDropped: the highlighted container stays highlighted (it is the one the answer goes into) */
static void puzzle_dropped(Puzzle *p, Answer *a) {
    Container *c;
    int wrong = 0;
    if (!puzzle_live(p) || !answer_live(a)) return;
    c = puzzle_best_container(p, a);
    if (!c) {
        answer_return_home(a);
        if (p->ncont && puzzle_all_solved(p)) obj_fire(&p->obj, "puzzleSolved");
        return;
    }
    container_put(c, a);
    if (!puzzle_live(p)) return;
    if (puzzle_all_full(p)) { obj_fire(&p->obj, "containersFull"); wrong = 1; if (!puzzle_live(p)) return; }
    if (puzzle_all_used(p)) { obj_fire(&p->obj, "answersUsed"); wrong = 1; if (!puzzle_live(p)) return; }
    if (puzzle_all_solved(p)) obj_fire(&p->obj, "puzzleSolved");
    else if (wrong) obj_fire(&p->obj, "puzzleWrong");
}

static void answer_down(Trinket *t, int x, int y) {
    Answer *a = (Answer *)t;
    (void)x; (void)y;
    if (!t->movable) return;
    a->dragging = 1;
    /* puzzle_DetachAnswer: the container it is lifted from is the highlighted one while it is still over it */
    if (puzzle_live(a->puzzle)) a->puzzle->hilite = container_live(a->container) ? a->container : NULL;
    answer_leave_container(a);
    if (!answer_live(a)) return;
    psnd(a->pickup_sound);
    obj_fire(&t->obj, "pickedUp");
}

static void answer_move(Trinket *t, int x, int y) {
    Answer *a = (Answer *)t;
    (void)x; (void)y;
    if (a->dragging && puzzle_live(a->puzzle)) puzzle_track(a->puzzle, a);
}

static void answer_up(Trinket *t, int x, int y) {
    Answer *a = (Answer *)t;
    (void)x; (void)y;
    if (!a->dragging) return;
    a->dragging = 0;
    obj_fire(&t->obj, "dropped");
    if (!answer_live(a)) return;
    if (puzzle_live(a->puzzle)) puzzle_dropped(a->puzzle, a);
    else answer_return_home(a);
}

static const TrinketOps answer_ops = { NULL, multi_hit, multi_tick, answer_down, answer_up, answer_move, multi_on_offset, multi_on_visible, multi_on_z };

void answer_init(Answer *a, int x, int y, int z) {
    multi_init(&a->m, &answer_ops, z);
    a->m.t.x = x; a->m.t.y = y;
    a->home_x = x; a->home_y = y; a->home_z = z;
    a->m.t.movable = 1;
    a->m.t.touchy = 1;
    a->m.t.cursor_up = 28;     /* open hand; closed hand while dragged (app_CreateMainWindows) */
    a->m.t.cursor_down = 29;
    a->snap_sound = a->gohome_sound = a->pickup_sound = -1;
    a->value = 0;
}

static int answer_set(Obj *o, const char *prop, Msg *m, const char *value) {
    Answer *a = (Answer *)o;
    int v = atoi(value);
    (void)m;
    if (!strcmp(prop, "homeX")) { a->home_x = v; if (!a->container) answer_move_to(a, v, a->m.t.y); return 1; }
    if (!strcmp(prop, "homeY")) { a->home_y = v; if (!a->container) answer_move_to(a, a->m.t.x, v); return 1; }
    if (!strcmp(prop, "snapSound")) { a->snap_sound = v; return 1; }
    if (!strcmp(prop, "goHomeSound")) { a->gohome_sound = v; return 1; }
    if (!strcmp(prop, "pickUpSound")) { a->pickup_sound = v; return 1; }
    if (!strcmp(prop, "extraLeft")) { a->extra_l = v; return 1; }
    if (!strcmp(prop, "extraTop")) { a->extra_t = v; return 1; }
    if (!strcmp(prop, "extraRight")) { a->extra_r = v; return 1; }
    if (!strcmp(prop, "extraBottom")) { a->extra_b = v; return 1; }
    if (!strcmp(prop, "attribute")) { snprintf(a->attr, sizeof a->attr, "%s", value); return 1; }
    if (!strcmp(prop, "value")) { a->value = v; return 1; }
    return 0;
}

static int answer_get(Obj *o, const char *prop, Msg *m, char *out, int outsz) {
    Answer *a = (Answer *)o;
    (void)m;
    if (!strcmp(prop, "homeX")) { out_int(out, outsz, a->home_x); return 1; }
    if (!strcmp(prop, "homeY")) { out_int(out, outsz, a->home_y); return 1; }
    if (!strcmp(prop, "isUsed")) { out_int(out, outsz, a->container != NULL || a->in_dropped_container); return 1; }
    if (!strcmp(prop, "snapSound")) { out_int(out, outsz, a->snap_sound); return 1; }
    if (!strcmp(prop, "goHomeSound")) { out_int(out, outsz, a->gohome_sound); return 1; }
    if (!strcmp(prop, "pickUpSound")) { out_int(out, outsz, a->pickup_sound); return 1; }
    if (!strcmp(prop, "extraLeft")) { out_int(out, outsz, a->extra_l); return 1; }
    if (!strcmp(prop, "extraTop")) { out_int(out, outsz, a->extra_t); return 1; }
    if (!strcmp(prop, "extraRight")) { out_int(out, outsz, a->extra_r); return 1; }
    if (!strcmp(prop, "extraBottom")) { out_int(out, outsz, a->extra_b); return 1; }
    if (!strcmp(prop, "attribute")) { out_str(out, outsz, a->attr); return 1; }
    if (!strcmp(prop, "value")) { out_int(out, outsz, a->value); return 1; }
    return 0;
}

/* ---------- the graphic part (id 1) shared by the graphic answers ---------- */

static Anim *answer_graphic(Answer *a) { return (Anim *)multi_find_trinket(&a->m, 1); }

static void answer_set_graphic(Answer *a, int id, int x, int y) {
    Anim *g;
    multi_remove_id(&a->m, 1);
    a->graphic_id = id;
    g = anim_create(&class_OMAnimation, sizeof(Anim), id, x, y);
    if (g) multi_add_part(&a->m, &g->t, 0, 1, 1);
}

/* playAnimation / stopAnimation on the graphic */
static int answer_graphic_play(Answer *a, const char *method) {
    Anim *g = answer_graphic(a);
    if (!strcmp(method, "playAnimation")) { if (g) { anim_start(g); anim_play(g); } return 1; }
    if (!strcmp(method, "stopAnimation")) { if (g) g->state = AS_PAUSED; return 1; }
    return 0;
}

/* ======================= RGraphicTextAnswer x y z graphicID text attribute value ======================= */

typedef struct {
    Trinket t;
    Answer *owner;
    int which;          /* 1: text on graphic 1; 2: the second text on graphic 2 (RDoubleGraphicTextAnswer) */
} AnsText;

static void anstext_draw(Trinket *t, u8 *fb, const ClipRect *clip) {
    Answer *a = ((AnsText *)t)->owner;
    int which = ((AnsText *)t)->which;
    const char *s;
    Trinket *g;
    int cx, cy, w, dx, dy;
    if (!answer_live(a) || !a->font) return;
    s = which == 2 ? a->text2 : a->text;
    dx = which == 2 ? a->text2_dx : a->text_dx;
    dy = which == 2 ? a->text2_dy : a->text_dy;
    if (!s[0]) return;
    g = multi_find_trinket(&a->m, which);
    if (g) { cx = g->x + g->w / 2; cy = g->y + g->h / 2; }
    else { cx = a->m.t.x + a->m.t.w / 2; cy = a->m.t.y + a->m.t.h / 2; }
    w = font_text_width(a->font, s);
    font_draw(a->font, fb, SCREEN_W, cx - w / 2 + dx, cy + (a->font->ascent - a->font->descent) / 2 + dy, s, (u8)a->text_color, clip);
}
static const TrinketOps anstext_ops = { anstext_draw, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL };
static const ObjClass class_AnswerText = { "AnswerText", &class_OMTrinket, NULL, NULL, NULL, NULL };

static int gta_set(Obj *o, const char *prop, Msg *m, const char *value) {
    Answer *a = (Answer *)o;
    (void)m;
    if (!strcmp(prop, "text")) { snprintf(a->text, sizeof a->text, "%s", value); return 1; }
    if (!strcmp(prop, "textColorIndex")) { a->text_color = atoi(value); return 1; }
    if (!strcmp(prop, "textOffsetX")) { a->text_dx = atoi(value); return 1; }
    if (!strcmp(prop, "textOffsetY")) { a->text_dy = atoi(value); return 1; }
    return 0;
}

static int gta_get(Obj *o, const char *prop, Msg *m, char *out, int outsz) {
    Answer *a = (Answer *)o;
    (void)m;
    if (!strcmp(prop, "text")) { out_str(out, outsz, a->text); return 1; }
    if (!strcmp(prop, "textColorIndex")) { out_int(out, outsz, a->text_color); return 1; }
    if (!strcmp(prop, "textOffsetX")) { out_int(out, outsz, a->text_dx); return 1; }
    if (!strcmp(prop, "textOffsetY")) { out_int(out, outsz, a->text_dy); return 1; }
    /* get graphicID id: replaces the graphic (RGraphicTextAnswer::get_graphicID 0042be7a does that) */
    if (!strcmp(prop, "graphicID")) { out_int(out, outsz, a->graphic_id); return 1; }
    return 0;
}

/* setFont name style size color | setFont fontID color */
static int gta_play(Obj *o, const char *method, Msg *m) {
    Answer *a = (Answer *)o;
    if (!strcmp(method, "setFont")) {
        const char *a1 = msg_next(m), *a2 = msg_next(m), *a3 = msg_next(m), *a4 = msg_next(m);
        if (!a3[0]) {
            Font *f = font_get(atoi(a1));
            if (f) a->font = f;
            a->text_color = atoi(a2);
        } else {
            a->font = font_for_truetype(a1, atoi(a3), atoi(a2));
            a->text_color = atoi(a4);
        }
        return 1;
    }
    if (answer_graphic_play(a, method)) return 1;
    return multi_play(o, method, m);
}

static const ObjClass class_RGraphicTextAnswer = { "RGraphicTextAnswer", &class_RAnswer, NULL, gta_set, gta_get, gta_play };

static Obj *new_RGraphicTextAnswer(Msg *m) {
    int x = msg_next_int(m), y = msg_next_int(m), z = msg_next_int(m), gid = msg_next_int(m);
    const char *text = msg_next(m), *attr = msg_next(m), *val = msg_next(m);
    Answer *a = (Answer *)obj_new(&class_RGraphicTextAnswer, sizeof(Answer));
    AnsText *tx;
    LOGT("RGraphicTextAnswer %d,%d z %d graphic %d text '%s' value '%s'\n", x, y, z, gid, text, val);
    answer_init(a, x, y, z);
    trinket_attach(&a->m.t);
    answer_set_graphic(a, gid, x, y);
    snprintf(a->text, sizeof a->text, "%s", text);
    snprintf(a->attr, sizeof a->attr, "%s", attr);
    a->value = atoi(val);
    a->font = font_default();
    tx = (AnsText *)obj_new(&class_AnswerText, sizeof(AnsText));
    trinket_init(&tx->t, &anstext_ops, x, y, 0, 0, 0);
    tx->owner = a;
    tx->which = 1;
    trinket_attach(&tx->t);
    multi_add_part(&a->m, &tx->t, 1, 2, 1);
    multi_recalc_bounds(&a->m);
    a->home_x = a->m.t.x; a->home_y = a->m.t.y;   /* home is where the bounds are (homeX/homeY move them) */
    return &a->m.t.obj;
}

/* ======================= RDoubleGraphicTextAnswer =======================
   x1 y1 graphic1 text1 x2 y2 graphic2 text2 z attribute [value] (0042372d): a phrase that wraps onto two
   lines as one answer. Graphic parts 1 and 2 (dz 0) at their own positions, each with its text centred on it
   (parts 3 and 4, dz 1); graphic1OffsetZ / graphic2OffsetZ put a box and its text at dz n / n + 1. */

static void dgta_layer_z(Answer *a, int gid, int dz) {
    Part *p;
    for (p = a->m.parts; p; p = p->next)
        if (p->id == gid || p->id == gid + 2) { p->dz = dz + (p->id == gid + 2); trinket_set_z(p->t, a->m.t.z + p->dz); }
}

static int dgta_set(Obj *o, const char *prop, Msg *m, const char *value) {
    Answer *a = (Answer *)o;
    int v = atoi(value);
    (void)m;
    if (!strcmp(prop, "text1")) { snprintf(a->text, sizeof a->text, "%s", value); return 1; }
    if (!strcmp(prop, "text2")) { snprintf(a->text2, sizeof a->text2, "%s", value); return 1; }
    if (!strcmp(prop, "textColorIndex")) { a->text_color = v; return 1; }
    if (!strcmp(prop, "text1OffsetX")) { a->text_dx = v; return 1; }
    if (!strcmp(prop, "text1OffsetY")) { a->text_dy = v; return 1; }
    if (!strcmp(prop, "text2OffsetX")) { a->text2_dx = v; return 1; }
    if (!strcmp(prop, "text2OffsetY")) { a->text2_dy = v; return 1; }
    if (!strcmp(prop, "graphic1OffsetZ")) { dgta_layer_z(a, 1, v); return 1; }
    if (!strcmp(prop, "graphic2OffsetZ")) { dgta_layer_z(a, 2, v); return 1; }
    return 0;
}

static int dgta_get(Obj *o, const char *prop, Msg *m, char *out, int outsz) {
    Answer *a = (Answer *)o;
    Part *p;
    (void)m;
    if (!strcmp(prop, "text1")) { out_str(out, outsz, a->text); return 1; }
    if (!strcmp(prop, "text2")) { out_str(out, outsz, a->text2); return 1; }
    if (!strcmp(prop, "textColorIndex")) { out_int(out, outsz, a->text_color); return 1; }
    if (!strcmp(prop, "text1OffsetX")) { out_int(out, outsz, a->text_dx); return 1; }
    if (!strcmp(prop, "text1OffsetY")) { out_int(out, outsz, a->text_dy); return 1; }
    if (!strcmp(prop, "text2OffsetX")) { out_int(out, outsz, a->text2_dx); return 1; }
    if (!strcmp(prop, "text2OffsetY")) { out_int(out, outsz, a->text2_dy); return 1; }
    if (!strcmp(prop, "graphic1OffsetZ") || !strcmp(prop, "graphic2OffsetZ")) {
        int id = prop[7] - '0';
        for (p = a->m.parts; p && p->id != id; p = p->next) {}
        out_int(out, outsz, p ? p->dz : 0);
        return 1;
    }
    return 0;
}

static int dgta_play(Obj *o, const char *method, Msg *m) {
    Answer *a = (Answer *)o;
    if (!strcmp(method, "playAnimations") || !strcmp(method, "stopAnimations")) {
        int i;
        for (i = 1; i <= 2; i++) {
            Anim *g = (Anim *)multi_find_trinket(&a->m, i);
            if (!g) continue;
            if (method[0] == 'p') { anim_start(g); anim_play(g); } else g->state = AS_PAUSED;
        }
        return 1;
    }
    return gta_play(o, method, m);   /* setFont */
}

static const ObjClass class_RDoubleGraphicTextAnswer = { "RDoubleGraphicTextAnswer", &class_RAnswer, NULL, dgta_set, dgta_get, dgta_play };

static Obj *new_RDoubleGraphicTextAnswer(Msg *m) {
    int x1 = msg_next_int(m), y1 = msg_next_int(m), g1 = msg_next_int(m);
    const char *t1 = msg_next(m);
    int x2 = msg_next_int(m), y2 = msg_next_int(m), g2 = msg_next_int(m);
    const char *t2 = msg_next(m);
    int z = msg_next_int(m), i;
    const char *attr = msg_next(m), *val = msg_next(m);
    Answer *a = (Answer *)obj_new(&class_RDoubleGraphicTextAnswer, sizeof(Answer));
    answer_init(a, x1 < x2 ? x1 : x2, y1 < y2 ? y1 : y2, z);
    trinket_attach(&a->m.t);
    snprintf(a->text, sizeof a->text, "%s", t1);
    snprintf(a->text2, sizeof a->text2, "%s", t2);
    snprintf(a->attr, sizeof a->attr, "%s", attr);
    a->value = atoi(val);
    a->font = font_default();
    for (i = 1; i <= 2; i++) {
        Anim *g = anim_create(&class_OMAnimation, sizeof(Anim), i == 1 ? g1 : g2, i == 1 ? x1 : x2, i == 1 ? y1 : y2);
        AnsText *tx;
        if (!g) continue;
        g->state = AS_PAUSED;
        multi_add_part(&a->m, &g->t, 0, i, 1);
        tx = (AnsText *)obj_new(&class_AnswerText, sizeof(AnsText));
        trinket_init(&tx->t, &anstext_ops, g->t.x, g->t.y, 0, 0, 0);
        tx->owner = a;
        tx->which = i;
        trinket_attach(&tx->t);
        multi_add_part(&a->m, &tx->t, 1, i + 2, 1);
    }
    multi_recalc_bounds(&a->m);
    a->home_x = a->m.t.x; a->home_y = a->m.t.y;
    LOGT("RDoubleGraphicTextAnswer '%s' / '%s' at %d,%d + %d,%d z %d attr '%s'\n", t1, t2, x1, y1, x2, y2, z, attr);
    return &a->m.t.obj;
}

/* ======================= RGraphicAnswer x y z graphicID attribute [value] ======================= */

static int ga_set(Obj *o, const char *prop, Msg *m, const char *value) {
    Answer *a = (Answer *)o;
    (void)m;
    if (!strcmp(prop, "hotPointX")) { a->hot_x = atoi(value); return 1; }
    if (!strcmp(prop, "hotPointY")) { a->hot_y = atoi(value); return 1; }
    if (!strcmp(prop, "isUsingHotPoint")) { a->use_hot = atoi(value); return 1; }
    return 0;
}
static int ga_get(Obj *o, const char *prop, Msg *m, char *out, int outsz) {
    Answer *a = (Answer *)o;
    (void)m;
    if (!strcmp(prop, "hotPointX")) { out_int(out, outsz, a->hot_x); return 1; }
    if (!strcmp(prop, "hotPointY")) { out_int(out, outsz, a->hot_y); return 1; }
    if (!strcmp(prop, "isUsingHotPoint")) { out_int(out, outsz, a->use_hot); return 1; }
    if (!strcmp(prop, "graphicID")) { out_int(out, outsz, a->graphic_id); return 1; }
    return 0;
}
static int ga_play(Obj *o, const char *method, Msg *m) {
    if (answer_graphic_play((Answer *)o, method)) return 1;
    if (!strcmp(method, "replacePaletteEntry")) return 1;
    return multi_play(o, method, m);
}
static const ObjClass class_RGraphicAnswer = { "RGraphicAnswer", &class_RAnswer, NULL, ga_set, ga_get, ga_play };

static Obj *new_RGraphicAnswer(Msg *m) {
    int x = msg_next_int(m), y = msg_next_int(m), z = msg_next_int(m), gid = msg_next_int(m);
    const char *attr = msg_next(m), *val = msg_next(m);
    Answer *a = (Answer *)obj_new(&class_RGraphicAnswer, sizeof(Answer));
    answer_init(a, x, y, z);
    trinket_attach(&a->m.t);
    answer_set_graphic(a, gid, x, y);
    multi_recalc_bounds(&a->m);
    a->home_x = a->m.t.x; a->home_y = a->m.t.y;
    snprintf(a->attr, sizeof a->attr, "%s", attr);
    a->value = atoi(val);
    return &a->m.t.obj;
}

/* ======================= RContainer ======================= */

static int container_set(Obj *o, const char *prop, Msg *m, const char *value);
static int container_get(Obj *o, const char *prop, Msg *m, char *out, int outsz);
static void container_destroy(Obj *o) {
    Container *c = (Container *)o;
    int i;
    for (i = 0; i < c->n; i++)
        if (answer_live(c->ans[i]) && c->ans[i]->container == c) { c->ans[i]->container = NULL; c->ans[i]->in_dropped_container = 1; }
    c->n = 0;
    for (i = 0; i < c->nmatches; i++) free(c->matches[i]);
    free(c->matches);
    c->matches = NULL; c->nmatches = 0;
    multi_destroy(o);
}
const ObjClass class_RContainer = { "RContainer", &class_OMMultiTrinket, container_destroy, container_set, container_get, multi_play };

/* RContainer::OffsetBy 0042341a: the held answers move with the container (CWS3's sled carries its words off) */
static void container_on_offset(Trinket *t, int dx, int dy) {
    Container *c = (Container *)t;
    int i;
    multi_on_offset(t, dx, dy);
    for (i = 0; i < c->n; i++) if (answer_live(c->ans[i])) trinket_offset(&c->ans[i]->m.t, dx, dy);
}
static const TrinketOps container_ops = { NULL, NULL, multi_tick, NULL, NULL, NULL, container_on_offset, multi_on_visible, multi_on_z };

/* the container's own rectangle (the graphic's bounds when it has one) */
static void container_rect(Container *c, int *x0, int *y0, int *x1, int *y1) {
    if (c->m.parts) multi_recalc_bounds(&c->m);
    *x0 = c->m.t.x; *y0 = c->m.t.y; *x1 = c->m.t.x + c->m.t.w; *y1 = c->m.t.y + c->m.t.h;
}

/* overlap area of the answer's drop rect with the container */
static int container_overlap(Container *c, Answer *a) {
    int ax0, ay0, ax1, ay1, cx0, cy0, cx1, cy1, w, h;
    answer_drop_rect(a, &ax0, &ay0, &ax1, &ay1);
    container_rect(c, &cx0, &cy0, &cx1, &cy1);
    w = (ax1 < cx1 ? ax1 : cx1) - (ax0 > cx0 ? ax0 : cx0);
    h = (ay1 < cy1 ? ay1 : cy1) - (ay0 > cy0 ? ay0 : cy0);
    return w > 0 && h > 0 ? w * h : 0;
}

void container_init(Container *c, const ContainerOps *cops, int x, int y, int w, int h, int z) {
    multi_init(&c->m, &container_ops, z);
    c->m.t.x = x; c->m.t.y = y; c->m.t.w = w; c->m.t.h = h;
    c->m.t.touchy = 0;
    c->cops = cops;
    c->enabled = 1;
    c->slide_sound = -1;
}

static void container_set_graphic(Container *c, int id, int x, int y) {
    Anim *g = anim_create(&class_OMAnimation, sizeof(Anim), id, x, y);
    if (g) { multi_add_part(&c->m, &g->t, 0, 1, 1); g->t.touchy = 0; }
}

static int container_set(Obj *o, const char *prop, Msg *m, const char *value) {
    Container *c = (Container *)o;
    int v = atoi(value), i;
    (void)m;
    if (!strcmp(prop, "enabled")) {
        c->enabled = v ? 1 : 0;
        for (i = 0; i < c->n; i++) if (answer_live(c->ans[i])) answer_set_enabled(c->ans[i], c->enabled);
        return 1;
    }
    if (!strcmp(prop, "lockCorrectAnswers")) { c->lock = v; return 1; }
    if (!strcmp(prop, "rejectIncorrectAnswers")) { c->reject = v; return 1; }
    if (!strcmp(prop, "highlighted")) { c->hilited = v; return 1; }
    if (!strcmp(prop, "slideSound")) { c->slide_sound = v; return 1; }
    if (!strcmp(prop, "deltaZ")) { c->delta_z = v; return 1; }
    return 0;
}

static int container_get(Obj *o, const char *prop, Msg *m, char *out, int outsz) {
    Container *c = (Container *)o;
    (void)m;
    if (!strcmp(prop, "answerCount")) { out_int(out, outsz, c->n); return 1; }
    if (!strcmp(prop, "enabled")) { out_int(out, outsz, c->enabled); return 1; }
    if (!strcmp(prop, "isFull")) { out_int(out, outsz, c->cops->full(c)); return 1; }
    if (!strcmp(prop, "isSolved")) { out_int(out, outsz, c->cops->solved(c)); return 1; }
    if (!strcmp(prop, "lockCorrectAnswers")) { out_int(out, outsz, c->lock); return 1; }
    if (!strcmp(prop, "rejectIncorrectAnswers")) { out_int(out, outsz, c->reject); return 1; }
    if (!strcmp(prop, "highlighted")) { out_int(out, outsz, c->hilited); return 1; }
    if (!strcmp(prop, "slideSound")) { out_int(out, outsz, c->slide_sound); return 1; }
    if (!strcmp(prop, "deltaZ")) { out_int(out, outsz, c->delta_z); return 1; }
    return 0;
}

static int container_graphic_play(Container *c, const char *method) {
    Anim *g = (Anim *)multi_find_trinket(&c->m, 1);
    if (!strcmp(method, "playAnimation")) { if (g) { anim_start(g); anim_play(g); } return 1; }
    if (!strcmp(method, "stopAnimation")) { if (g) g->state = AS_PAUSED; return 1; }
    return 0;
}

/* ======================= RHorizontalValueContainer =======================
   Answers sit side by side in a row; full when their widths fill it; solved when the sum of their
   'value's equals the target. */

static int ans_left(Answer *a) { int x0, y0, x1, y1; answer_drop_rect(a, &x0, &y0, &x1, &y1); return x0; }
static int ans_width(Answer *a) { int x0, y0, x1, y1; answer_drop_rect(a, &x0, &y0, &x1, &y1); return x1 - x0; }

static int row_used_width(Container *c) {
    int i, w = 0;
    for (i = 0; i < c->n; i++) if (answer_live(c->ans[i])) w += ans_width(c->ans[i]);
    return w;
}

static int hrow_accepts(Container *c, Answer *a, int *score) {
    int x0, y0, x1, y1;
    *score = container_overlap(c, a);
    if (!c->enabled || !*score) return 0;
    container_rect(c, &x0, &y0, &x1, &y1);
    return row_used_width(c) + ans_width(a) <= x1 - x0;
}

static int hrow_full(Container *c) {
    int x0, y0, x1, y1;
    container_rect(c, &x0, &y0, &x1, &y1);
    return row_used_width(c) >= x1 - x0;
}

static void answer_shift_x(Answer *a, int dx) { if (dx) trinket_offset(&a->m.t, dx, 0); }

/* sort left to right, push overlapping answers apart and keep the row inside the container;
   then the z order (deltaZ) as hvcontainer_LayoutRow */
static void hrow_layout(Container *c, Answer *added) {
    int x0, y0, x1, y1, i, j, edge, moved = 0;
    container_rect(c, &x0, &y0, &x1, &y1);
    for (i = 1; i < c->n; i++)
        for (j = i; j > 0 && ans_left(c->ans[j]) < ans_left(c->ans[j - 1]); j--) { Answer *t = c->ans[j]; c->ans[j] = c->ans[j - 1]; c->ans[j - 1] = t; }
    /* the answers left of the new one that it covers move left */
    for (i = 0; i < c->n && c->ans[i] != added; i++) {}
    if (i < c->n) {
        edge = ans_left(added);
        for (j = i - 1; j >= 0; j--) {
            int r = ans_left(c->ans[j]) + ans_width(c->ans[j]);
            if (r <= edge) break;
            answer_shift_x(c->ans[j], edge - r); moved = 1;
            edge = ans_left(c->ans[j]);
        }
    }
    edge = x0;   /* left to right: nothing left of the container or overlapping its left neighbour */
    for (i = 0; i < c->n; i++) {
        if (ans_left(c->ans[i]) < edge) { answer_shift_x(c->ans[i], edge - ans_left(c->ans[i])); if (c->ans[i] != added) moved = 1; }
        edge = ans_left(c->ans[i]) + ans_width(c->ans[i]);
    }
    edge = x1;   /* right to left: nothing past the right end */
    for (i = c->n - 1; i >= 0; i--) {
        int r = ans_left(c->ans[i]) + ans_width(c->ans[i]);
        if (r > edge) { answer_shift_x(c->ans[i], edge - r); if (c->ans[i] != added) moved = 1; }
        edge = ans_left(c->ans[i]);
    }
    for (i = 0; i < c->n; i++) {
        int z = c->m.t.z + 1;
        if (c->delta_z > 0) z += i * c->delta_z;
        else if (c->delta_z < 0) z += (c->n - 1 - i) * -c->delta_z;
        trinket_set_z(&c->ans[i]->m.t, z);
    }
    if (moved) psnd(c->slide_sound);
}

static void hrow_add(Container *c, Answer *a) {
    int x0, y0, x1, y1, ax0, ay0, ax1, ay1;
    container_rect(c, &x0, &y0, &x1, &y1);
    answer_drop_rect(a, &ax0, &ay0, &ax1, &ay1);
    container_list_answer(c, a);
    trinket_offset(&a->m.t, 0, y0 - ay0);   /* SnapIntoPlace: onto the row */
    psnd(a->snap_sound);
    hrow_layout(c, a);
    LOGT("row container %d,%d %dx%d z %d: answer now %d,%d z %d\n", x0, y0, x1 - x0, y1 - y0, c->m.t.z, a->m.t.x, a->m.t.y, a->m.t.z);
}

static void hrow_removed(Container *c, Answer *a) { (void)c; (void)a; }

static int hvc_sum(Container *c) {
    int i, s = 0;
    for (i = 0; i < c->n; i++) if (answer_live(c->ans[i])) s += c->ans[i]->value;
    return s;
}
static int hvc_solved(Container *c) { return hvc_sum(c) == c->target; }

static const ContainerOps hvc_cops = { hrow_accepts, hrow_add, hrow_removed, hrow_full, hvc_solved, NULL, NULL, NULL };

static int hvc_set(Obj *o, const char *prop, Msg *m, const char *value) {
    Container *c = (Container *)o;
    (void)m;
    if (!strcmp(prop, "value")) { c->target = atoi(value); return 1; }
    return 0;
}
static int hvc_get(Obj *o, const char *prop, Msg *m, char *out, int outsz) {
    Container *c = (Container *)o;
    (void)m;
    if (!strcmp(prop, "value")) { out_int(out, outsz, c->target); return 1; }
    if (!strcmp(prop, "answerValue")) { out_int(out, outsz, hvc_sum(c)); return 1; }
    return 0;
}
static int hvc_play(Obj *o, const char *method, Msg *m) {
    if (container_graphic_play((Container *)o, method)) return 1;
    return multi_play(o, method, m);
}
static const ObjClass class_RHorizontalValueContainer = { "RHorizontalValueContainer", &class_RContainer, NULL, hvc_set, hvc_get, hvc_play };

/* RHorizontalValueContainer x y w h z target | graphicID x y z target | graphicID z target */
static Obj *new_RHorizontalValueContainer(Msg *m) {
    const char *a[6];
    int i;
    Container *c = (Container *)obj_new(&class_RHorizontalValueContainer, sizeof(Container));
    for (i = 0; i < 6; i++) a[i] = msg_next(m);
    if (!a[3][0]) {
        container_init(c, &hvc_cops, 0, 0, 0, 0, atoi(a[1]));
        trinket_attach(&c->m.t);
        container_set_graphic(c, atoi(a[0]), USE_AO_COORDS, USE_AO_COORDS);
        c->target = atoi(a[2]);
    } else if (!a[5][0]) {
        container_init(c, &hvc_cops, 0, 0, 0, 0, atoi(a[3]));
        trinket_attach(&c->m.t);
        container_set_graphic(c, atoi(a[0]), atoi(a[1]), atoi(a[2]));
        c->target = atoi(a[4]);
    } else {
        container_init(c, &hvc_cops, atoi(a[0]), atoi(a[1]), atoi(a[2]), atoi(a[3]), atoi(a[4]));
        trinket_attach(&c->m.t);
        c->target = atoi(a[5]);
    }
    return &c->m.t.obj;
}

/* ======================= RAttributeContainer =======================
   Holds one answer; solved when that answer's attribute equals the container's. An answer with a hot
   point (RGraphicAnswer isUsingHotPoint) is accepted when the hot point is inside (or, with
   doPixelCompare, over an opaque pixel of the graphic); otherwise by overlap area. */

static int attr_accepts(Container *c, Answer *a, int *score) {
    int ok = c->enabled && c->n == 0;
    Trinket *g = multi_find_trinket(&c->m, 1);
    if (a->use_hot) {
        int hx = a->m.t.x + a->hot_x, hy = a->m.t.y + a->hot_y, x0, y0, x1, y1;
        if (c->pixel_compare && g) *score = g->ops && g->ops->hit ? g->ops->hit(g, hx, hy) : 0;
        else { container_rect(c, &x0, &y0, &x1, &y1); *score = hx >= x0 && hx < x1 && hy >= y0 && hy < y1; }
    } else *score = container_overlap(c, a);
    if (!*score) ok = 0;
    if (c->reject && strcmp(c->attr, a->attr) != 0) ok = 0;
    return ok;
}

static void attr_add(Container *c, Answer *a) {
    int x0, y0, x1, y1, tx, ty;
    container_rect(c, &x0, &y0, &x1, &y1);
    if (c->anchor) { tx = x0 + c->anchor_x; ty = y0 + c->anchor_y; }
    else { tx = x0; ty = y0; }
    if (a->use_hot) { tx -= a->hot_x; ty -= a->hot_y; }
    answer_move_to(a, tx, ty);
    psnd(a->snap_sound);
    trinket_set_z(&a->m.t, c->m.t.z + 1);
    container_list_answer(c, a);
}

static int attr_full(Container *c) { return c->n == 1; }
static int attr_solved(Container *c) { return c->n == 1 && answer_live(c->ans[0]) && !strcmp(c->ans[0]->attr, c->attr); }

static const ContainerOps attr_cops = { attr_accepts, attr_add, hrow_removed, attr_full, attr_solved, NULL, NULL, NULL };

static int attr_set(Obj *o, const char *prop, Msg *m, const char *value) {
    Container *c = (Container *)o;
    (void)m;
    if (!strcmp(prop, "attribute")) { snprintf(c->attr, sizeof c->attr, "%s", value); return 1; }
    if (!strcmp(prop, "anchorAnswerAtPoint")) { c->anchor = atoi(value); return 1; }
    if (!strcmp(prop, "answerAnchorPointX")) { c->anchor_x = atoi(value); return 1; }
    if (!strcmp(prop, "answerAnchorPointY")) { c->anchor_y = atoi(value); return 1; }
    if (!strcmp(prop, "doPixelCompare")) { c->pixel_compare = atoi(value); return 1; }
    return 0;
}
static int attr_get(Obj *o, const char *prop, Msg *m, char *out, int outsz) {
    Container *c = (Container *)o;
    (void)m;
    if (!strcmp(prop, "attribute")) { out_str(out, outsz, c->attr); return 1; }
    if (!strcmp(prop, "answerProperty")) {
        /* attrContainer_GetHeldAttribute 00417475: the named property of the one held answer */
        const char *name = msg_next(m);
        Msg none = { 0, NULL, 0 };
        out_str(out, outsz, "");
        if (c->n == 1 && answer_live(c->ans[0])) obj_get(&c->ans[0]->m.t.obj, name, &none, out, outsz);
        return 1;
    }
    if (!strcmp(prop, "anchorAnswerAtPoint")) { out_int(out, outsz, c->anchor); return 1; }
    if (!strcmp(prop, "answerAnchorPointX")) { out_int(out, outsz, c->anchor_x); return 1; }
    if (!strcmp(prop, "answerAnchorPointY")) { out_int(out, outsz, c->anchor_y); return 1; }
    if (!strcmp(prop, "doPixelCompare")) { out_int(out, outsz, c->pixel_compare); return 1; }
    return 0;
}
static int attr_play(Obj *o, const char *method, Msg *m) {
    if (container_graphic_play((Container *)o, method)) return 1;
    if (!strcmp(method, "replacePaletteEntry")) return 1;
    return multi_play(o, method, m);
}
static const ObjClass class_RAttributeContainer = { "RAttributeContainer", &class_RContainer, NULL, attr_set, attr_get, attr_play };

/* RAttributeContainer graphicID z attribute | graphicID x y z attribute | x y w h z attribute */
static Obj *new_RAttributeContainer(Msg *m) {
    const char *a[6];
    int i;
    Container *c = (Container *)obj_new(&class_RAttributeContainer, sizeof(Container));
    for (i = 0; i < 6; i++) a[i] = msg_next(m);
    if (!a[3][0]) {
        container_init(c, &attr_cops, 0, 0, 0, 0, atoi(a[1]));
        trinket_attach(&c->m.t);
        container_set_graphic(c, atoi(a[0]), USE_AO_COORDS, USE_AO_COORDS);
        snprintf(c->attr, sizeof c->attr, "%s", a[2]);
    } else if (!a[5][0]) {
        container_init(c, &attr_cops, 0, 0, 0, 0, atoi(a[3]));
        trinket_attach(&c->m.t);
        container_set_graphic(c, atoi(a[0]), atoi(a[1]), atoi(a[2]));
        snprintf(c->attr, sizeof c->attr, "%s", a[4]);
    } else {
        container_init(c, &attr_cops, atoi(a[0]), atoi(a[1]), atoi(a[2]), atoi(a[3]), atoi(a[4]));
        trinket_attach(&c->m.t);
        snprintf(c->attr, sizeof c->attr, "%s", a[5]);
    }
    return &c->m.t.obj;
}

/* ======================= RFabricContainer (CWS2: cutting cloth) =======================
   RFabricContainer segAOID x y z pixelsPerUnit segmentsPerUnit units (00428c44): segmentsPerUnit * units
   segment animations (parts id 2.., segment k at dz k) stacked down the cloth, a unit every pixelsPerUnit
   pixels. While the scissors are over it, the segments from the one they overlap most down to the bottom are
   'covered': they show sequence 2, and the info animation (part 1, infoAOID) shows sequence covered + 1.
   Solved when the covered count equals correctSegments. */

static Anim *fab_part(Container *c, int id) { return (Anim *)multi_find_trinket(&c->m, id); }
/* slot 0x160 (frame, 0): show that frame (1 = plain / the label, 2 = cut; the info's frame n+1 = "n/d") */
static void fab_seq(Anim *a, int frame) {
    if (!a) return;
    a->state = AS_PAUSED;
    anim_set_frame(a, frame);
}

/* fabric_CountCoveredSegments 004292a7 */
static int fab_count(Container *c, Answer *a) {
    int i, best = 0, n = 0, ax0, ay0, ax1, ay1;
    answer_drop_rect(a, &ax0, &ay0, &ax1, &ay1);
    for (i = 0; i < c->seg_count; i++) {
        Anim *s = fab_part(c, i + 2);
        int w, h;
        if (!s) continue;
        w = (ax1 < s->t.x + s->t.w ? ax1 : s->t.x + s->t.w) - (ax0 > s->t.x ? ax0 : s->t.x);
        h = (ay1 < s->t.y + s->t.h ? ay1 : s->t.y + s->t.h) - (ay0 > s->t.y ? ay0 : s->t.y);
        if (w > 0 && h > 0 && w * h > best) { best = w * h; n = c->seg_count - i; }
    }
    return best > 0 ? n : 0;
}

static void fab_show(Container *c, int from, int to, int seq) {
    int i;
    for (i = from; i < to; i++) fab_seq(fab_part(c, i + 2), seq);
}

/* OnAnswerFlyOn 00429061 */
static void fab_flyon(Container *c, Answer *a) {
    c->covered = fab_count(c, a);
    LOGT("fabric: fly on, %d covered\n", c->covered);
    fab_show(c, c->seg_count - c->covered, c->seg_count, 2);
    fab_seq(fab_part(c, 1), c->covered + 1);
}

/* OnAnswerFlyOff 00428f94 */
static void fab_flyoff(Container *c, Answer *a) {
    (void)a;
    fab_show(c, c->seg_count - c->covered, c->seg_count, 1);
    c->covered = 0;
    fab_seq(fab_part(c, 1), 1);
}

/* fabric_UpdateSegments 0042919c (the answer's move link while it is over the cloth) */
static void fab_track(Container *c, Answer *a) {
    int n = fab_count(c, a);
    if (n > c->covered) fab_show(c, c->seg_count - n, c->seg_count - c->covered, 2);
    else if (n < c->covered) fab_show(c, c->seg_count - c->covered, c->seg_count - n, 1);
    c->covered = n;
    fab_seq(fab_part(c, 1), c->covered + 1);
}

/* AcceptsAnswer 00429391 */
static int fab_accepts(Container *c, Answer *a, int *score) {
    *score = container_overlap(c, a);
    return c->enabled && c->n == 0 && *score > 0;
}

/* AddAnswer 00428e6a: the scissors snap onto the top covered segment (or the middle of the cloth) */
static void fab_add(Container *c, Answer *a) {
    Anim *s = c->covered > 0 ? fab_part(c, c->seg_count + 2 - c->covered) : NULL;
    int x0, y0, x1, y1;
    if (s) { x0 = s->t.x; y0 = s->t.y; x1 = s->t.x + s->t.w; y1 = s->t.y + s->t.h; }
    else container_rect(c, &x0, &y0, &x1, &y1);
    answer_snap_into(a, x0, y0, x1, y1);
    trinket_set_z(&a->m.t, c->m.t.z + c->seg_count);
    fab_seq(fab_part(c, 1), c->covered + 1);
    container_list_answer(c, a);
    LOGT("fabric: scissors on %d of %d segments (right: %d)\n", c->covered, c->seg_count, c->correct_segs);
}

static int fab_full(Container *c) { return c->n == 1; }
static int fab_solved(Container *c) { return c->covered == c->correct_segs; }

static const ContainerOps fab_cops = { fab_accepts, fab_add, hrow_removed, fab_full, fab_solved, fab_flyon, fab_flyoff, fab_track };

/* set infoAOID 00429927: centred on the cloth, infoVerticalOffset below its top */
static void fab_set_info(Container *c, int id) {
    Anim *g;
    int x0, y0, x1, y1;
    multi_remove_id(&c->m, 1);
    c->info_aoid = id;
    container_rect(c, &x0, &y0, &x1, &y1);
    g = anim_create(&class_OMAnimation, sizeof(Anim), id, USE_AO_COORDS, USE_AO_COORDS);
    if (!g) return;
    trinket_move_to(&g->t, x0 + (x1 - x0 - g->t.w) / 2, y0 + c->info_dy);
    g->t.touchy = 0;
    multi_add_part(&c->m, &g->t, 0, 1, 1);
}

static int fab_set(Obj *o, const char *prop, Msg *m, const char *value) {
    Container *c = (Container *)o;
    (void)m;
    if (!strcmp(prop, "correctSegments")) { c->correct_segs = atoi(value); return 1; }
    if (!strcmp(prop, "infoAOID")) { fab_set_info(c, atoi(value)); return 1; }
    if (!strcmp(prop, "infoVerticalOffset")) {
        Anim *g = fab_part(c, 1);
        int y = c->m.t.y;
        c->info_dy = atoi(value);
        if (g) { Anim *s0 = fab_part(c, 2); if (s0) y = s0->t.y; trinket_move_to(&g->t, g->t.x, y + c->info_dy); }
        return 1;
    }
    return 0;
}
static int fab_get(Obj *o, const char *prop, Msg *m, char *out, int outsz) {
    Container *c = (Container *)o;
    (void)m;
    if (!strcmp(prop, "correctSegments")) { out_int(out, outsz, c->correct_segs); return 1; }
    if (!strcmp(prop, "infoAOID")) { out_int(out, outsz, c->info_aoid); return 1; }
    if (!strcmp(prop, "infoVerticalOffset")) { out_int(out, outsz, c->info_dy); return 1; }
    return 0;
}
static int fab_play(Obj *o, const char *method, Msg *m) {
    Container *c = (Container *)o;
    if (!strcmp(method, "replacePaletteEntry")) {
        int from = msg_next_int(m), to = msg_next_int(m), i;
        for (i = 0; i < c->seg_count; i++) { Anim *s = fab_part(c, i + 2); if (s) anim_replace_color(s, from, to); }
        return 1;
    }
    return multi_play(o, method, m);
}
static const ObjClass class_RFabricContainer = { "RFabricContainer", &class_RContainer, NULL, fab_set, fab_get, fab_play };

static Obj *new_RFabricContainer(Msg *m) {
    int id = msg_next_int(m), x = msg_next_int(m), y = msg_next_int(m), z = msg_next_int(m);
    int ppu = msg_next_int(m), per = msg_next_int(m), units = msg_next_int(m), k, segh;
    Container *c = (Container *)obj_new(&class_RFabricContainer, sizeof(Container));
    Anim *s;
    container_init(c, &fab_cops, 0, 0, 0, 0, z);
    trinket_attach(&c->m.t);
    c->seg_count = per * units;
    c->correct_segs = -1;
    s = anim_create(&class_OMAnimation, sizeof(Anim), id, x, y);
    if (!s) return &c->m.t.obj;
    s->t.touchy = 0;
    multi_add_part(&c->m, &s->t, 0, 2, 1);
    segh = s->t.h;
    for (k = 1; k < c->seg_count; k++) {
        int sy = y + (k / per) * ppu + (per > 1 ? (k % per) * (ppu - segh + 1) / (per - 1) : 0);
        s = anim_create(&class_OMAnimation, sizeof(Anim), id, x, sy);
        if (!s) continue;
        s->t.touchy = 0;
        multi_add_part(&c->m, &s->t, k, k + 2, 1);
    }
    LOGT("RFabricContainer %d at %d,%d: %d segments (%d per unit, %d px per unit)\n", id, x, y, c->seg_count, per, ppu);
    return &c->m.t.obj;
}

/* ======================= RHorizontalContainer (OWS2) =======================
   x y w h z | graphicID x y z | graphicID z (new_RHorizontalContainer 0042cc39). A row like
   RHorizontalValueContainer (AddAnswer 0042c4f2: the answer is centred vertically in the row, the others make
   room); solved when the answers' attributes read left to right are one of the addAnswerMatch strings
   (IsSolved 0042cb34). */

static char *hc_concat(Container *c, char *buf, int size) {
    int i;
    buf[0] = 0;
    for (i = 0; i < c->n; i++)
        if (answer_live(c->ans[i])) strncat(buf, c->ans[i]->attr, (size_t)(size - 1 - (int)strlen(buf)));
    return buf;
}

static void hc_add(Container *c, Answer *a) {
    int x0, y0, x1, y1, ax0, ay0, ax1, ay1;
    container_rect(c, &x0, &y0, &x1, &y1);
    answer_drop_rect(a, &ax0, &ay0, &ax1, &ay1);
    container_list_answer(c, a);
    answer_snap_into(a, ax0, c->m.t.y, ax1, y1);
    hrow_layout(c, a);
}

static int hc_solved(Container *c) {
    char buf[512];
    int i;
    hc_concat(c, buf, sizeof buf);
    for (i = 0; i < c->nmatches; i++) if (!strcmp(c->matches[i], buf)) return 1;
    return 0;
}

static const ContainerOps hc_cops = { hrow_accepts, hc_add, hrow_removed, hrow_full, hc_solved, NULL, NULL, NULL };

static int hc_get(Obj *o, const char *prop, Msg *m, char *out, int outsz) {
    Container *c = (Container *)o;
    char buf[512];
    (void)m;
    if (!strcmp(prop, "answerMatchString")) { out_str(out, outsz, hc_concat(c, buf, sizeof buf)); return 1; }
    return 0;
}
static int hc_play(Obj *o, const char *method, Msg *m) {
    Container *c = (Container *)o;
    if (!strcmp(method, "addAnswerMatch")) {
        c->matches = realloc(c->matches, (size_t)(c->nmatches + 1) * sizeof *c->matches);
        c->matches[c->nmatches++] = xstrdup(msg_next(m));
        return 1;
    }
    if (!strcmp(method, "dumpAnswerMatches")) {
        int i;
        for (i = 0; i < c->nmatches; i++) free(c->matches[i]);
        c->nmatches = 0;
        return 1;
    }
    return hvc_play(o, method, m);
}
static const ObjClass class_RHorizontalContainer = { "RHorizontalContainer", &class_RContainer, NULL, NULL, hc_get, hc_play };

static Obj *new_RHorizontalContainer(Msg *m) {
    const char *a[5];
    int i;
    Container *c = (Container *)obj_new(&class_RHorizontalContainer, sizeof(Container));
    for (i = 0; i < 5; i++) a[i] = msg_next(m);
    if (!a[2][0]) {
        container_init(c, &hc_cops, 0, 0, 0, 0, atoi(a[1]));
        trinket_attach(&c->m.t);
        container_set_graphic(c, atoi(a[0]), USE_AO_COORDS, USE_AO_COORDS);
    } else if (!a[4][0]) {
        container_init(c, &hc_cops, 0, 0, 0, 0, atoi(a[3]));
        trinket_attach(&c->m.t);
        container_set_graphic(c, atoi(a[0]), atoi(a[1]), atoi(a[2]));
    } else {
        container_init(c, &hc_cops, atoi(a[0]), atoi(a[1]), atoi(a[2]), atoi(a[3]), atoi(a[4]));
        trinket_attach(&c->m.t);
    }
    return &c->m.t.obj;
}

/* ======================= RStackingContainer (OWS1) =======================
   x y w h z value count | graphicID z value count | graphicID x y z value count (new_RStackingContainer 00447787).
   Answers pile up from the bottom (AddAnswer 004472bd: centred in the row above the stack); taking one out
   drops the ones above it (RemoveAnswer 00447604). Solved when the answers' values add up to 'value' and,
   unless solvedAnswerCount is -1, there are that many. */

static int ans_height(Answer *a) { int x0, y0, x1, y1; answer_drop_rect(a, &x0, &y0, &x1, &y1); return y1 - y0; }
static int ans_top(Answer *a) { int x0, y0, x1, y1; answer_drop_rect(a, &x0, &y0, &x1, &y1); return y0; }

static int stack_height(Container *c) {
    int i, h = 0;
    for (i = 0; i < c->n; i++) if (answer_live(c->ans[i])) h += ans_height(c->ans[i]);
    return h;
}

static int stack_accepts(Container *c, Answer *a, int *score) {
    int x0, y0, x1, y1;
    *score = container_overlap(c, a);
    container_rect(c, &x0, &y0, &x1, &y1);
    return c->enabled && stack_height(c) + ans_height(a) <= y1 - y0 && *score > 0;
}

static void stack_add(Container *c, Answer *a) {
    int x0, y0, x1, y1, h = ans_height(a);
    container_rect(c, &x0, &y0, &x1, &y1);
    answer_snap_into(a, x0, c->stack_top - h, x1, c->stack_top);
    c->stack_top -= h;
    trinket_set_z(&a->m.t, c->m.t.z + 1 + c->n);
    container_list_answer(c, a);
}

static void stack_removed(Container *c, Answer *a) {
    int i, h = ans_height(a), top = ans_top(a), moved = 0;
    c->stack_top += h;
    for (i = 0; i < c->n; i++)
        if (answer_live(c->ans[i]) && ans_top(c->ans[i]) < top) { trinket_offset(&c->ans[i]->m.t, 0, h); moved = 1; }
    if (moved) psnd(c->slide_sound);
}

/* IsFull 0044750e returns "the stack is lower than the container" (as the original; no script uses it) */
static int stack_full(Container *c) { int x0, y0, x1, y1; container_rect(c, &x0, &y0, &x1, &y1); return stack_height(c) < y1 - y0; }
static int stack_solved(Container *c) { return hvc_sum(c) == c->target && (c->solved_count == -1 || c->solved_count == c->n); }

static const ContainerOps stack_cops = { stack_accepts, stack_add, stack_removed, stack_full, stack_solved, NULL, NULL, NULL };

static int stack_set(Obj *o, const char *prop, Msg *m, const char *value) {
    Container *c = (Container *)o;
    (void)m;
    if (!strcmp(prop, "value")) { c->target = atoi(value); return 1; }
    if (!strcmp(prop, "solvedAnswerCount")) { c->solved_count = atoi(value); return 1; }
    if (!strcmp(prop, "droppedSound")) { c->slide_sound = atoi(value); return 1; }
    return 0;
}
static int stack_get(Obj *o, const char *prop, Msg *m, char *out, int outsz) {
    Container *c = (Container *)o;
    (void)m;
    if (!strcmp(prop, "value")) { out_int(out, outsz, c->target); return 1; }
    if (!strcmp(prop, "answerValue")) { out_int(out, outsz, hvc_sum(c)); return 1; }
    if (!strcmp(prop, "solvedAnswerCount")) { out_int(out, outsz, c->solved_count); return 1; }
    if (!strcmp(prop, "droppedSound")) { out_int(out, outsz, c->slide_sound); return 1; }
    return 0;
}
static const ObjClass class_RStackingContainer = { "RStackingContainer", &class_RContainer, NULL, stack_set, stack_get, hvc_play };

static Obj *new_RStackingContainer(Msg *m) {
    const char *a[7];
    int i, x0, y0, x1, y1;
    Container *c = (Container *)obj_new(&class_RStackingContainer, sizeof(Container));
    for (i = 0; i < 7; i++) a[i] = msg_next(m);
    if (!a[4][0]) {          /* graphicID z value count */
        container_init(c, &stack_cops, 0, 0, 0, 0, atoi(a[1]));
        trinket_attach(&c->m.t);
        container_set_graphic(c, atoi(a[0]), USE_AO_COORDS, USE_AO_COORDS);
        c->target = atoi(a[2]); c->solved_count = atoi(a[3]);
    } else if (!a[6][0]) {   /* graphicID x y z value count */
        container_init(c, &stack_cops, 0, 0, 0, 0, atoi(a[3]));
        trinket_attach(&c->m.t);
        container_set_graphic(c, atoi(a[0]), atoi(a[1]), atoi(a[2]));
        c->target = atoi(a[4]); c->solved_count = atoi(a[5]);
    } else {                 /* x y w h z value count */
        container_init(c, &stack_cops, atoi(a[0]), atoi(a[1]), atoi(a[2]), atoi(a[3]), atoi(a[4]));
        trinket_attach(&c->m.t);
        c->target = atoi(a[5]); c->solved_count = atoi(a[6]);
    }
    c->slide_sound = -1;
    container_rect(c, &x0, &y0, &x1, &y1);
    c->stack_top = y1;
    return &c->m.t.obj;
}

/* ======================= RPuzzle ======================= */

static void puzzle_destroy(Obj *o) {
    Puzzle *p = (Puzzle *)o;
    int i;
    for (i = 0; i < p->nans; i++) if (answer_live(p->ans[i]) && p->ans[i]->puzzle == p) p->ans[i]->puzzle = NULL;
    p->nans = p->ncont = 0;
}

static Answer *lookup_answer(const char *var) {
    Obj *o = mps_lookup_object(var);
    if (!o || o->dead || !obj_is_a(o, &class_RAnswer)) { LOGI("RPuzzle: %s is not an answer\n", var); return NULL; }
    return (Answer *)o;
}
static Container *lookup_container(const char *var) {
    Obj *o = mps_lookup_object(var);
    if (!o || o->dead || !obj_is_a(o, &class_RContainer)) { LOGI("RPuzzle: %s is not a container\n", var); return NULL; }
    return (Container *)o;
}

static void puzzle_add_answer(Puzzle *p, Answer *a) {
    int i;
    for (i = 0; i < p->nans; i++) if (p->ans[i] == a) return;
    if (p->nans < PZ_MAX) p->ans[p->nans++] = a;
    a->puzzle = p;
}

static void puzzle_remove_answer(Puzzle *p, Answer *a) {
    int i;
    for (i = 0; i < p->nans; i++)
        if (p->ans[i] == a) { memmove(&p->ans[i], &p->ans[i + 1], (size_t)(p->nans - i - 1) * sizeof p->ans[0]); p->nans--; break; }
    if (a->puzzle == p) a->puzzle = NULL;
    answer_leave_container(a);
}

static int puzzle_play(Obj *o, const char *method, Msg *m) {
    Puzzle *p = (Puzzle *)o;
    int i;
    if (!strcmp(method, "addAnswer")) { Answer *a = lookup_answer(msg_next(m)); if (a) puzzle_add_answer(p, a); return 1; }
    if (!strcmp(method, "addContainer")) {
        Container *c = lookup_container(msg_next(m));
        if (c && p->ncont < PZ_MAX) {
            for (i = 0; i < p->ncont && p->cont[i] != c; i++) {}
            if (i == p->ncont) p->cont[p->ncont++] = c;
            c->lock = p->lock; c->reject = p->reject;
        }
        return 1;
    }
    if (!strcmp(method, "addAnswerToContainer")) {
        Answer *a = lookup_answer(msg_next(m));
        Container *c = lookup_container(msg_next(m));
        if (a && c) container_put(c, a);
        return 1;
    }
    if (!strcmp(method, "removeAnswer")) { Answer *a = lookup_answer(msg_next(m)); if (a) puzzle_remove_answer(p, a); return 1; }
    if (!strcmp(method, "removeAnswerFromContainer")) {
        Answer *a = lookup_answer(msg_next(m));
        if (a) { answer_leave_container(a); if (answer_live(a)) answer_return_home(a); }
        return 1;
    }
    if (!strcmp(method, "removeContainer")) {
        Container *c = lookup_container(msg_next(m));
        for (i = 0; c && i < p->ncont; i++)
            if (p->cont[i] == c) { memmove(&p->cont[i], &p->cont[i + 1], (size_t)(p->ncont - i - 1) * sizeof p->cont[0]); p->ncont--; break; }
        return 1;
    }
    if (!strcmp(method, "anchorAnswers") || !strcmp(method, "unanchorAnswers")) {
        int on = method[0] == 'u';
        for (i = 0; i < p->nans; i++) if (answer_live(p->ans[i])) answer_set_enabled(p->ans[i], on);
        return 1;
    }
    if (!strcmp(method, "reset")) {   /* every answer out of its container and home */
        for (i = 0; i < p->nans; i++)
            if (answer_live(p->ans[i])) { answer_leave_container(p->ans[i]); if (answer_live(p->ans[i])) answer_return_home(p->ans[i]); }
        return 1;
    }
    if (!strcmp(method, "shiftAnswers") || !strcmp(method, "shiftContainers")) {
        int dx = msg_next_int(m), dy = msg_next_int(m);
        if (method[5] == 'A') {
            for (i = 0; i < p->nans; i++) if (answer_live(p->ans[i])) { p->ans[i]->home_x += dx; p->ans[i]->home_y += dy; trinket_offset(&p->ans[i]->m.t, dx, dy); }
        } else {
            for (i = 0; i < p->ncont; i++) if (container_live(p->cont[i])) trinket_offset(&p->cont[i]->m.t, dx, dy);
        }
        return 1;
    }
    if (!strcmp(method, "setAnswer") || !strcmp(method, "setContainer") || !strcmp(method, "setPuzzleText") ||
        !strcmp(method, "setPuzzleTextFont") || !strcmp(method, "setPuzzleGraphic") || !strcmp(method, "start")) {
        LOGI("RPuzzle.%s: datasets are not used by the scripts; ignored\n", method);
        return 1;
    }
    return 0;
}

static int puzzle_set(Obj *o, const char *prop, Msg *m, const char *value) {
    Puzzle *p = (Puzzle *)o;
    int v = atoi(value);
    (void)m;
    if (!strcmp(prop, "lockCorrectAnswers")) { p->lock = v; return 1; }
    if (!strcmp(prop, "rejectIncorrectAnswers")) { p->reject = v; return 1; }
    if (!strcmp(prop, "scrambleAnswers")) { p->scramble = v; return 1; }
    if (!strcmp(prop, "puzzleTextColorIndex")) { p->text_color = v; return 1; }
    return 0;
}

static int puzzle_get(Obj *o, const char *prop, Msg *m, char *out, int outsz) {
    Puzzle *p = (Puzzle *)o;
    (void)m;
    if (!strcmp(prop, "isSolved")) { out_int(out, outsz, p->ncont > 0 && puzzle_all_solved(p)); return 1; }
    if (!strcmp(prop, "areContainersFull")) { out_int(out, outsz, puzzle_all_full(p)); return 1; }
    if (!strcmp(prop, "areAnswersUsed")) { out_int(out, outsz, puzzle_all_used(p)); return 1; }
    if (!strcmp(prop, "lockCorrectAnswers")) { out_int(out, outsz, p->lock); return 1; }
    if (!strcmp(prop, "rejectIncorrectAnswers")) { out_int(out, outsz, p->reject); return 1; }
    if (!strcmp(prop, "scrambleAnswers")) { out_int(out, outsz, p->scramble); return 1; }
    if (!strcmp(prop, "puzzleTextColorIndex")) { out_int(out, outsz, p->text_color); return 1; }
    return 0;
}

static const ObjClass class_RPuzzle = { "RPuzzle", NULL, puzzle_destroy, puzzle_set, puzzle_get, puzzle_play };

static Obj *new_RPuzzle(Msg *m) {
    (void)m;
    return obj_new(&class_RPuzzle, sizeof(Puzzle));
}

void puzzle_register(void) {
    class_register("RPuzzle", new_RPuzzle);
    class_register("RGraphicTextAnswer", new_RGraphicTextAnswer);
    class_register("RGraphicAnswer", new_RGraphicAnswer);
    class_register("RDoubleGraphicTextAnswer", new_RDoubleGraphicTextAnswer);
    class_register("RHorizontalValueContainer", new_RHorizontalValueContainer);
    class_register("RAttributeContainer", new_RAttributeContainer);
    class_register("RFabricContainer", new_RFabricContainer);
    class_register("RStackingContainer", new_RStackingContainer);
    class_register("RHorizontalContainer", new_RHorizontalContainer);
}
