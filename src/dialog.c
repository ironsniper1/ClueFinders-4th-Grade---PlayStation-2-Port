/* RDialog (00425a34): a modal box made of parts. Script: RDialog <picture aseq> <z>; play addButton <aseq> <value>;
   play addGraphic <aseq>; event buttonPressed; get selectedButton.

   Parts (multi_AddPart dz / id): a full-screen RHotSpot that swallows every click outside the box (dz 1), the box
   picture (dz 2), graphics (dialog_AddAnim, dz 3) and RPButtons (dialog_AddButton, dz 4) whose click link
   stores the button and fires buttonPressed (dialog_FireButtonPressed 00425e1c).
   While a dialog exists the window's key link (+0x34) is cleared, so no RKbdInp gets keys; the destructor puts
   the previous link back. */
#include "multi.h"
#include "anim.h"

typedef struct Dialog { Multi m; int selected; int has_selected; } Dialog;

int g_keys_blocked;   /* read by input_key (ports.c) */

/* ---------- buttons: RPButton frames (1 normal, 2 pressed); the link runs on release inside ---------- */

typedef struct { Anim a; Dialog *d; int value; int pressed; } DBtn;

static void dbtn_down(Trinket *t, int x, int y) {
    DBtn *b = (DBtn *)t;
    (void)x; (void)y;
    anim_set_frame(&b->a, 2);
    b->pressed = 1;
}

static void dbtn_move(Trinket *t, int x, int y) {
    DBtn *b = (DBtn *)t;
    if (b->pressed) anim_set_frame(&b->a, anim_hit(t, x, y) ? 2 : 1);
}

static void dbtn_up(Trinket *t, int x, int y) {
    DBtn *b = (DBtn *)t;
    Dialog *d = b->d;
    if (!b->pressed) return;
    b->pressed = 0;
    anim_set_frame(&b->a, 1);
    if (!anim_hit(t, x, y) || d->m.t.obj.dead) return;
    d->selected = b->value;
    d->has_selected = 1;
    obj_fire(&d->m.t.obj, "buttonPressed");   /* the handler usually drops the dialog */
}

static const TrinketOps dbtn_ops = { anim_draw, anim_hit, anim_tick, dbtn_down, dbtn_up, dbtn_move, NULL, NULL, NULL };

/* ---------- the click blocker ---------- */

static const TrinketOps blocker_ops = { NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL };

static Anim *dlg_anim(Dialog *d, int seq, int dz) {
    Anim *a = anim_create(&class_OMAnimation, sizeof(Anim), seq, USE_AO_COORDS, USE_AO_COORDS);
    if (!a) return NULL;
    multi_add_part(&d->m, &a->t, dz, 1, 1);
    a->t.touchy = 1;   /* clicks on the box do nothing */
    return a;
}

static int dlg_play(Obj *o, const char *method, Msg *m) {
    Dialog *d = (Dialog *)o;
    if (!strcmp(method, "addButton")) {
        int seq = msg_next_int(m), value = msg_next_int(m);
        DBtn *b = (DBtn *)anim_create(&class_OMAnimation, sizeof(DBtn), seq, USE_AO_COORDS, USE_AO_COORDS);
        if (!b) return 1;
        b->a.t.ops = &dbtn_ops;
        b->a.state = AS_PAUSED;
        b->d = d;
        b->value = value;
        multi_add_part(&d->m, &b->a.t, 4, 1, 1);
        b->a.t.touchy = 1;
        anim_set_frame(&b->a, 1);
        return 1;
    }
    if (!strcmp(method, "addGraphic")) { dlg_anim(d, msg_next_int(m), 3); return 1; }
    return 0;   /* OMMultiTrinket's methods via the class chain */
}

static int dlg_get(Obj *o, const char *prop, Msg *m, char *out, int outsz) {
    Dialog *d = (Dialog *)o;
    if (!strcmp(prop, "selectedButton")) {
        if (d->has_selected) out_int(out, outsz, d->selected); else out_str(out, outsz, "");
        return 1;
    }
    (void)m;
    return 0;
}

static void dlg_destroy(Obj *o) {
    if (g_keys_blocked > 0) g_keys_blocked--;
    multi_destroy(o);
}

static const ObjClass class_RDialog = { "RDialog", &class_OMMultiTrinket, dlg_destroy, NULL, dlg_get, dlg_play };

static Obj *new_RDialog(Msg *m) {
    int pic = msg_next_int(m), z = msg_next_int(m);
    Dialog *d = (Dialog *)obj_new(&class_RDialog, sizeof(Dialog));
    Trinket *blk;
    multi_init(&d->m, &multi_ops, z);
    d->m.parts_touchy = 1;   /* the buttons take their own clicks */
    trinket_attach(&d->m.t);
    d->m.t.touchy = 0;
    dlg_anim(d, pic, 2);
    blk = (Trinket *)obj_new(&class_OMTrinket, sizeof(Trinket));
    trinket_init(blk, &blocker_ops, 0, 0, SCREEN_W, SCREEN_H, 0);
    trinket_attach(blk);
    multi_add_part(&d->m, blk, 1, 1, 1);
    blk->touchy = 1;
    g_keys_blocked++;
    return &d->m.t.obj;
}

void dialog_register(void) { class_register("RDialog", new_RDialog); }
