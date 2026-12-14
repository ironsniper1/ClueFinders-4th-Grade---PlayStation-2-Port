/* OMMultiTrinket and RHotSpot. */
#include "multi.h"
#include "mps.h"

const TrinketOps multi_ops = { NULL, multi_hit, multi_tick, NULL, NULL, NULL, multi_on_offset, multi_on_visible, multi_on_z };
static int multi_set(Obj *o, const char *prop, Msg *m, const char *value);
const ObjClass class_OMMultiTrinket = { "OMMultiTrinket", &class_OMTrinket, multi_destroy, multi_set, multi_get, multi_play };

/* multi_DeletePartEntry: parts the engine made die with the owner; script trinkets are only unlinked */
static void part_release(Part *p) {
    if (p->t->obj.dead) return;
    if (p->borrowed) p->t->owner = NULL;
    else obj_drop(&p->t->obj);
}

static void part_apply_visibility(Multi *m, Part *p) {
    int v = m->t.visible && p->shown;
    if (p->t->visible != v) trinket_set_visible(p->t, v);
}

void multi_init(Multi *m, const TrinketOps *ops, int z) {
    trinket_init(&m->t, ops, 0, 0, 0, 0, z);
}

Part *multi_add_part(Multi *m, Trinket *part, int dz, int id, int shown) {
    Part *p = xcalloc(1, sizeof *p), **pp;
    p->t = part;
    p->dz = dz;
    p->id = id;
    p->shown = shown;
    for (pp = &m->parts; *pp; pp = &(*pp)->next) {}
    *pp = p;
    part->owner = &m->t;
    if (!m->parts_touchy) part->touchy = 0;   /* the owner takes the mouse; it hit-tests its parts */
    part->movable = 0;
    part->stamped = m->t.stamped;
    trinket_set_z(part, m->t.z + dz);
    part_apply_visibility(m, p);
    multi_recalc_bounds(m);
    return p;
}

Part *multi_find(Multi *m, int id) {
    Part *p;
    for (p = m->parts; p; p = p->next)
        if (p->id == id && !p->t->obj.dead) return p;
    return NULL;
}

Trinket *multi_find_trinket(Multi *m, int id) {
    Part *p = multi_find(m, id);
    return p ? p->t : NULL;
}

void multi_show_part(Multi *m, Part *p, int shown) {
    if (!p) return;
    p->shown = shown ? 1 : 0;
    part_apply_visibility(m, p);
}

void multi_show_id(Multi *m, int id, int shown) {
    Part *p;
    for (p = m->parts; p; p = p->next)
        if (p->id == id) multi_show_part(m, p, shown);
}

void multi_remove_id(Multi *m, int id) {
    Part **pp = &m->parts;
    while (*pp) {
        Part *p = *pp;
        if (p->id == id) {
            *pp = p->next;
            part_release(p);
            free(p);
        } else pp = &p->next;
    }
    multi_recalc_bounds(m);
}

void multi_recalc_bounds(Multi *m) {
    Part *p;
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0, any = 0;
    for (p = m->parts; p; p = p->next) {
        Trinket *t = p->t;
        if (t->obj.dead || t->w <= 0 || t->h <= 0) continue;
        if (!any) { x0 = t->x; y0 = t->y; x1 = t->x + t->w; y1 = t->y + t->h; any = 1; }
        else {
            if (t->x < x0) x0 = t->x;
            if (t->y < y0) y0 = t->y;
            if (t->x + t->w > x1) x1 = t->x + t->w;
            if (t->y + t->h > y1) y1 = t->y + t->h;
        }
    }
    if (any) { m->t.x = x0; m->t.y = y0; m->t.w = x1 - x0; m->t.h = y1 - y0; }
}

int multi_hit(Trinket *t, int x, int y) {
    Multi *m = (Multi *)t;
    Part *p;
    for (p = m->parts; p; p = p->next) {
        Trinket *q = p->t;
        if (q->obj.dead || !q->visible) continue;
        if (q->ops && q->ops->hit ? q->ops->hit(q, x, y) : (x >= q->x && y >= q->y && x < q->x + q->w && y < q->y + q->h)) return 1;
    }
    return 0;
}

void multi_on_offset(Trinket *t, int dx, int dy) {
    Multi *m = (Multi *)t;
    Part *p;
    for (p = m->parts; p; p = p->next)
        if (!p->t->obj.dead) trinket_offset(p->t, dx, dy);
}

void multi_on_visible(Trinket *t, int v) {
    Multi *m = (Multi *)t;
    Part *p;
    (void)v;
    for (p = m->parts; p; p = p->next)
        if (!p->t->obj.dead) part_apply_visibility(m, p);
}

void multi_on_z(Trinket *t, int z) {
    Multi *m = (Multi *)t;
    Part *p;
    for (p = m->parts; p; p = p->next)
        if (!p->t->obj.dead) trinket_set_z(p->t, z + p->dz);
}

void multi_tick(Trinket *t, u32 now) {
    (void)now;
    multi_recalc_bounds((Multi *)t);
}

void multi_destroy(Obj *o) {
    Multi *m = (Multi *)o;
    Part *p = m->parts, *n;
    trinket_destroy(o);
    while (p) {
        n = p->next;
        part_release(p);
        free(p);
        p = n;
    }
    m->parts = NULL;
}

int multi_play(Obj *o, const char *method, Msg *m) {
    Multi *mt = (Multi *)o;
    if (!strcmp(method, "addTrinket")) {
        const char *var = msg_next(m);
        int dz = msg_next_int(m), id = msg_next_int(m);
        Obj *part = mps_lookup_object(var);   /* symtab_LookupByName without taking it (play_addTrinket 00415688) */
        if (part && obj_is_a(part, &class_OMTrinket)) multi_add_part(mt, (Trinket *)part, dz, id, ((Trinket *)part)->visible)->borrowed = 1;
        else LOGI("addTrinket: %s is not a trinket\n", var);
        return 1;
    }
    if (!strcmp(method, "removeTrinkets")) {
        while (msg_remaining(m) > 0) multi_remove_id(mt, msg_next_int(m));
        return 1;
    }
    if (!strcmp(method, "stamp") || !strcmp(method, "unstamp")) {
        Part *p;
        int st = method[0] == 's';
        for (p = mt->parts; p; p = p->next)
            if (!p->t->obj.dead) { if (st) trinket_stamp(p->t); else { p->t->stamped = 0; } }
        mt->t.stamped = st;
        if (!st) trinket_set_visible(&mt->t, 1);
        return 1;
    }
    return 0;
}

/* isCorralled only matters while the user drags the owner; script multi-trinkets are never dragged */
static int multi_set(Obj *o, const char *prop, Msg *m, const char *value) {
    (void)o; (void)m; (void)value;
    return !strcmp(prop, "isCorralled");
}

int multi_get(Obj *o, const char *prop, Msg *m, char *out, int outsz) {
    (void)m;
    multi_recalc_bounds((Multi *)o);
    if (!strcmp(prop, "isCorralled")) { out_int(out, outsz, 0); return 1; }
    (void)o; (void)out; (void)outsz;
    return 0;
}

static Obj *new_OMMultiTrinket(Msg *m) {
    Multi *mt = (Multi *)obj_new(&class_OMMultiTrinket, sizeof(Multi));
    (void)m;
    multi_init(mt, &multi_ops, 0);
    trinket_attach(&mt->t);
    return &mt->t.obj;
}

/* ======================= RHotSpot x1 y1 x2 y2 z ======================= */

typedef struct { Trinket t; int outlined; int pressed; } HotSpot;

static void plot(u8 *fb, int x, int y, const ClipRect *c) {
    if (x >= c->x0 && x < c->x1 && y >= c->y0 && y < c->y1) fb[y * SCREEN_W + x] = 255;
}

/* RHotSpot::DrawContent: a 1-pixel frame in the palette's black (index 255) when 'outlined' */
static void hotspot_draw(Trinket *t, u8 *fb, const ClipRect *clip) {
    int x, y;
    if (!((HotSpot *)t)->outlined || t->w <= 0 || t->h <= 0) return;
    for (x = t->x; x < t->x + t->w; x++) { plot(fb, x, t->y, clip); plot(fb, x, t->y + t->h - 1, clip); }
    for (y = t->y; y < t->y + t->h; y++) { plot(fb, t->x, y, clip); plot(fb, t->x + t->w - 1, y, clip); }
}

static void hotspot_down(Trinket *t, int x, int y) { (void)x; (void)y; ((HotSpot *)t)->pressed = 1; }
static void hotspot_up(Trinket *t, int x, int y) {
    HotSpot *h = (HotSpot *)t;
    if (h->pressed && x >= t->x && y >= t->y && x < t->x + t->w && y < t->y + t->h) obj_fire(&t->obj, "hit");
    h->pressed = 0;
}

static int hotspot_set(Obj *o, const char *prop, Msg *m, const char *value) {
    (void)m;
    if (!strcmp(prop, "outlined")) { ((HotSpot *)o)->outlined = atoi(value); return 1; }
    return 0;
}
static int hotspot_get(Obj *o, const char *prop, Msg *m, char *out, int outsz) {
    (void)m;
    if (!strcmp(prop, "outlined")) { out_int(out, outsz, ((HotSpot *)o)->outlined); return 1; }
    return 0;
}

static const TrinketOps hotspot_ops = { hotspot_draw, NULL, NULL, hotspot_down, hotspot_up, NULL, NULL, NULL, NULL };
static const ObjClass class_RHotSpot = { "RHotSpot", &class_OMTrinket, NULL, hotspot_set, hotspot_get, NULL };

static Obj *new_RHotSpot(Msg *m) {
    int x1 = msg_next_int(m), y1 = msg_next_int(m), x2 = msg_next_int(m), y2 = msg_next_int(m), z = msg_next_int(m);
    HotSpot *h = (HotSpot *)obj_new(&class_RHotSpot, sizeof(HotSpot));
    trinket_init(&h->t, &hotspot_ops, x1, y1, x2 - x1, y2 - y1, z);
    h->t.movable = 0;
    trinket_attach(&h->t);
    return &h->t.obj;
}

void multi_register(void) {
    class_register("OMMultiTrinket", new_OMMultiTrinket);
    class_register("RHotSpot", new_RHotSpot);
}
