/* RBackPack x y z: the open backpack (RBackPack 0041d7f1 .. 0041e8a0).
   A multi-trinket with the backpack picture (ASEQ 20, part id 1) and up to 12 item animations in a 4 x 3 grid,
   filled from the player's backpack slots (RWorldPort backpackItemPresent 0..11). A hotspot on the flap
   (x+80, y+18)-(x+100, y+48) closes it: 'closed' fires and the script drops the object.
   Items can be dragged out: dropped outside the backpack, 'objectDropped' fires with droppedObjectIndex / ID /
   X / Y / W / H (backpack_OnObjectDropped 0041df5e); an item the script did not remove goes back to its slot.
   'play bp addObject id' shows the item in the first free slot and stores it in the player record
   (play_addObject 0041e11d); 'play bp removeObject slot' takes it out (play_removeObject 0041e795).
   The backpack itself can be dragged around and stays on the screen (isCorralled). */
#include "multi.h"
#include "anim.h"
#include "mps.h"

#define BP_SLOTS 12
#define BP_PICTURE 20

int  player_backpack_item(int slot);
void player_backpack_set(int slot, int id);

typedef struct BackPack BackPack;

typedef struct {
    Anim a;
    BackPack *bp;
    int slot;
} BPItem;

typedef struct {
    Trinket t;
    BackPack *bp;
    int pressed;
} BPClose;

struct BackPack {
    Multi m;
    BPItem *item[BP_SLOTS];
    int item_id[BP_SLOTS];
    int sx[BP_SLOTS], sy[BP_SLOTS];   /* slot position relative to the backpack */
    BPClose *close;
    int dropped_index, dropped_x, dropped_y, dropped_w, dropped_h;
};

/* item table 004a9204: the item's picture is the same animation the locations show (objectAOIDs) */
static const short g_item_aseq[29] = {
    -1, 1013, 1002, 1003, 1004, 1005, 1006, 1007, 1008, 1009, 1010, 1011, 1012,
    11000, 11004, 11008, 11012, 11001, 11005, 11009, 11013, 11002, 11006, 11010, 11014, 11003, 11007, 11011, 11015
};

static const ObjClass class_BPItem = { "BackPackItem", &class_OMAnimation, NULL, NULL, NULL, NULL };
static const ObjClass class_BPClose = { "BackPackClose", &class_OMTrinket, NULL, NULL, NULL, NULL };

static void item_home(BackPack *bp, int i) {
    if (bp->item[i] && !bp->item[i]->a.t.obj.dead)
        trinket_move_to(&bp->item[i]->a.t, bp->m.t.x + bp->sx[i], bp->m.t.y + bp->sy[i]);
}

/* backpack_OnObjectDropped */
static void item_up(Trinket *t, int x, int y) {
    BPItem *it = (BPItem *)t;
    BackPack *bp = it->bp;
    int i = it->slot;
    (void)x; (void)y;
    if (!bp || bp->m.t.obj.dead) return;
    bp->dropped_index = i;
    multi_recalc_bounds(&bp->m);
    if (!trinket_intersects(t, &bp->m.t)) {
        bp->dropped_x = t->x;
        bp->dropped_y = t->y;
        bp->dropped_w = t->w;
        bp->dropped_h = t->h;
        LOGT("backpack: item %d (slot %d) dropped at %d,%d\n", bp->item_id[i], i, t->x, t->y);
        obj_fire(&bp->m.t.obj, "objectDropped");
        if (bp->m.t.obj.dead) return;
    }
    if (bp->item[i] == it) item_home(bp, i);
}

static const TrinketOps item_ops = { anim_draw, anim_hit, anim_tick, NULL, item_up, NULL, NULL, NULL, NULL };

/* backpack_AddItem: into 'slot', or the first free slot when slot is -1; returns the slot or -1 */
static int bp_add_item(BackPack *bp, int id, int slot) {
    BPItem *it;
    if (id < 1 || id > 28 || g_item_aseq[id] < 0) return -1;
    if (slot == -1) {
        for (slot = 0; slot < BP_SLOTS && bp->item[slot]; slot++) {}
        if (slot == BP_SLOTS) return -1;
    } else if (slot < 0 || slot >= BP_SLOTS || bp->item[slot]) return -1;
    it = (BPItem *)anim_create(&class_BPItem, sizeof(BPItem), g_item_aseq[id], USE_AO_COORDS, USE_AO_COORDS);
    if (!it) return -1;
    it->a.t.ops = &item_ops;
    it->a.t.movable = 1;
    it->a.t.cursor_up = 28;
    it->a.t.cursor_down = 29;
    it->bp = bp;
    it->slot = slot;
    bp->item[slot] = it;
    bp->item_id[slot] = id;
    /* centred in a 36 x 28 cell; the grid starts at (16, 74) */
    bp->sx[slot] = (36 - it->a.t.w) / 2 + (slot % 4) * 36 + 16;
    bp->sy[slot] = (28 - it->a.t.h) / 2 + (slot / 4) * 28 + 74;
    item_home(bp, slot);
    trinket_set_z(&it->a.t, bp->m.t.z + 1);
    return slot;
}

static void bp_remove_item(BackPack *bp, int slot) {
    if (slot < 0 || slot >= BP_SLOTS || !bp->item[slot]) return;
    if (!bp->item[slot]->a.t.obj.dead) obj_drop(&bp->item[slot]->a.t.obj);
    bp->item[slot] = NULL;
    bp->item_id[slot] = 0;
}

/* ---- the close hotspot (an RHotSpot whose click link is backpack_FireClosed) ---- */

static void close_down(Trinket *t, int x, int y) { (void)x; (void)y; ((BPClose *)t)->pressed = 1; }
static void close_up(Trinket *t, int x, int y) {
    BPClose *c = (BPClose *)t;
    BackPack *bp = c->bp;
    int inside = x >= t->x && y >= t->y && x < t->x + t->w && y < t->y + t->h;
    if (!c->pressed || !inside) { c->pressed = 0; return; }
    c->pressed = 0;
    if (!bp || bp->m.t.obj.dead) return;
    /* backpack_FireClosed: the close link goes away, then 'closed' (the scripts drop the backpack) */
    bp->close = NULL;
    c->bp = NULL;
    obj_drop(&c->t.obj);
    LOGT("backpack: closed\n");
    obj_fire(&bp->m.t.obj, "closed");
}

static const TrinketOps close_ops = { NULL, NULL, NULL, close_down, close_up, NULL, NULL, NULL, NULL };

/* ---- the backpack ---- */

/* RBackPack::OffsetBy moves the items and the close hotspot with it; isCorralled keeps it on the screen */
static void bp_on_offset(Trinket *t, int dx, int dy) {
    BackPack *bp = (BackPack *)t;
    int i, cx = 0, cy = 0;
    multi_on_offset(t, dx, dy);
    for (i = 0; i < BP_SLOTS; i++)
        if (bp->item[i] && !bp->item[i]->a.t.obj.dead && g_win.captured != &bp->item[i]->a.t)
            trinket_offset(&bp->item[i]->a.t, dx, dy);
    if (bp->close) trinket_offset(&bp->close->t, dx, dy);
    multi_recalc_bounds(&bp->m);
    if (t->x < 0) cx = -t->x; else if (t->x + t->w > SCREEN_W) cx = SCREEN_W - (t->x + t->w);
    if (t->y < 0) cy = -t->y; else if (t->y + t->h > SCREEN_H) cy = SCREEN_H - (t->y + t->h);
    if ((cx || cy) && t->w <= SCREEN_W && t->h <= SCREEN_H) trinket_offset(t, cx, cy);
}

static void bp_on_z(Trinket *t, int z) {
    BackPack *bp = (BackPack *)t;
    int i;
    multi_on_z(t, z);
    for (i = 0; i < BP_SLOTS; i++)
        if (bp->item[i] && !bp->item[i]->a.t.obj.dead) trinket_set_z(&bp->item[i]->a.t, z + 1);
    if (bp->close) trinket_set_z(&bp->close->t, z + 1);
}

static void bp_on_visible(Trinket *t, int v) {
    BackPack *bp = (BackPack *)t;
    int i;
    multi_on_visible(t, v);
    for (i = 0; i < BP_SLOTS; i++)
        if (bp->item[i] && !bp->item[i]->a.t.obj.dead) trinket_set_visible(&bp->item[i]->a.t, v);
    if (bp->close) trinket_set_visible(&bp->close->t, v);
}

static const TrinketOps bp_ops = { NULL, multi_hit, multi_tick, NULL, NULL, NULL, bp_on_offset, bp_on_visible, bp_on_z };

static void bp_destroy(Obj *o) {
    BackPack *bp = (BackPack *)o;
    int i;
    for (i = 0; i < BP_SLOTS; i++) bp_remove_item(bp, i);
    if (bp->close) { bp->close->bp = NULL; if (!bp->close->t.obj.dead) obj_drop(&bp->close->t.obj); bp->close = NULL; }
    multi_destroy(o);
}

static int bp_get(Obj *o, const char *prop, Msg *m, char *out, int outsz) {
    BackPack *bp = (BackPack *)o;
    (void)m;
    if (!strcmp(prop, "droppedObjectIndex")) { out_int(out, outsz, bp->dropped_index); return 1; }
    if (!strcmp(prop, "droppedObjectID")) {
        int i = bp->dropped_index;
        out_int(out, outsz, (i >= 0 && i < BP_SLOTS) ? bp->item_id[i] : 0);
        return 1;
    }
    if (!strcmp(prop, "droppedObjectX")) { out_int(out, outsz, bp->dropped_x); return 1; }
    if (!strcmp(prop, "droppedObjectY")) { out_int(out, outsz, bp->dropped_y); return 1; }
    if (!strcmp(prop, "droppedObjectW")) { out_int(out, outsz, bp->dropped_w); return 1; }
    if (!strcmp(prop, "droppedObjectH")) { out_int(out, outsz, bp->dropped_h); return 1; }
    if (!strcmp(prop, "isCorralled")) { out_int(out, outsz, 1); return 1; }
    return 0;
}

static int bp_play(Obj *o, const char *method, Msg *m) {
    BackPack *bp = (BackPack *)o;
    if (!strcmp(method, "addObject")) {
        int id = msg_next_int(m), slot = bp_add_item(bp, id, -1);
        LOGT("backpack: addObject %d -> slot %d\n", id, slot);
        if (slot >= 0) player_backpack_set(slot, id);
        return 1;
    }
    if (!strcmp(method, "removeObject")) {
        int slot = msg_next_int(m);
        if (slot >= 0 && slot < BP_SLOTS && bp->item[slot]) {
            LOGT("backpack: removeObject slot %d (item %d)\n", slot, bp->item_id[slot]);
            bp_remove_item(bp, slot);
            player_backpack_set(slot, 0);
        }
        return 1;
    }
    return 0;
}

static const ObjClass class_RBackPack = { "RBackPack", &class_OMMultiTrinket, bp_destroy, NULL, bp_get, bp_play };

static Obj *new_RBackPack(Msg *m) {
    int x = msg_next_int(m), y = msg_next_int(m), z = msg_next_int(m), i;
    BackPack *bp = (BackPack *)obj_new(&class_RBackPack, sizeof(BackPack));
    Anim *pic;
    multi_init(&bp->m, &bp_ops, z);
    bp->m.t.movable = 1;
    trinket_attach(&bp->m.t);
    pic = anim_create(&class_OMAnimation, sizeof(Anim), BP_PICTURE, x, y);
    if (pic) multi_add_part(&bp->m, &pic->t, 0, 1, 1);
    else { trinket_init(&bp->m.t, &bp_ops, x, y, 0, 0, z); bp->m.t.movable = 1; }
    bp->dropped_index = -1;
    for (i = 0; i < BP_SLOTS; i++) {
        int id = player_backpack_item(i);
        if (id) bp_add_item(bp, id, i);
    }
    bp->close = (BPClose *)obj_new(&class_BPClose, sizeof(BPClose));
    trinket_init(&bp->close->t, &close_ops, bp->m.t.x + 80, bp->m.t.y + 18, 20, 30, z + 1);
    bp->close->t.movable = 0;
    bp->close->t.cursor_up = bp->close->t.cursor_down = 0;
    bp->close->bp = bp;
    trinket_attach(&bp->close->t);
    LOGT("backpack: opened at %d,%d z %d (%dx%d)\n", bp->m.t.x, bp->m.t.y, z, bp->m.t.w, bp->m.t.h);
    return &bp->m.t.obj;
}

void backpack_register(void) {
    class_register("RBackPack", new_RBackPack);
}
