/* RTrigger (0044832c) and RAnimationTrigger (0041b3e0): OMA's catapult lever and the timer that moves the rock.

   RTrigger is an OMAnimation pulled sideways: on mouse-down it remembers the frame and the mouse x
   (InvokeMouseDownLink 004484eb); while captured the frame is (x - pressX) / framePixelDelta + pressFrame
   (InvokeMouseMoveLink 00448536), and the first move plays sfxID once; on release it fires 'fired' when the
   frame changed and 'clicked' when it did not (InvokeMouseUpLink 004485af).

   RAnimationTrigger is not a trinket: a task that fires 'newFrame' framesPerSecond times a second between
   'play start' and 'play stop' (play_start 0041b803, animTrigger_OnTimer 0041b869: at most one event per
   tick, the next time advances by 1000 / fps). */
#include "anim.h"
#include "sound.h"
#include "platform.h"

/* ---------------- RTrigger ---------------- */

typedef struct {
    Anim a;
    int drag_sound_played;   /* +0x194 */
    int frame_pixel_delta;   /* +0x19c, default 5 */
    int press_frame;         /* +0x1a0 */
    int press_x;             /* +0x1a4 */
    int sfx_id;              /* +0x1a8, -1 = none */
} Trig;

static void trig_down(Trinket *t, int x, int y) {
    Trig *g = (Trig *)t;
    (void)y;
    g->press_frame = g->a.frame;
    g->press_x = x;
    g->drag_sound_played = 0;
}

static void trig_move(Trinket *t, int x, int y) {
    Trig *g = (Trig *)t;
    int d = g->frame_pixel_delta ? g->frame_pixel_delta : 1;
    (void)y;
    anim_set_frame(&g->a, (x - g->press_x) / d + g->press_frame);
    if (!g->drag_sound_played && g->sfx_id != -1) {
        snd_play(g->sfx_id, 0, 100, NULL, NULL);
        g->drag_sound_played = 1;
    }
}

static void trig_up(Trinket *t, int x, int y) {
    Trig *g = (Trig *)t;
    (void)x; (void)y;
    LOGT("RTrigger: released at frame %d (pressed at %d)\n", g->a.frame, g->press_frame);
    obj_fire(&t->obj, g->a.frame != g->press_frame ? "fired" : "clicked");
}

static const TrinketOps trig_ops = { anim_draw, anim_hit, anim_tick, trig_down, trig_up, trig_move, NULL, NULL, NULL };

static int trig_set(Obj *o, const char *prop, Msg *m, const char *value) {
    Trig *g = (Trig *)o;
    (void)m;
    if (!strcmp(prop, "framePixelDelta")) { g->frame_pixel_delta = atoi(value); return 1; }
    if (!strcmp(prop, "sfxID")) { g->sfx_id = (short)atoi(value); return 1; }
    return 0;
}

static int trig_get(Obj *o, const char *prop, Msg *m, char *out, int outsz) {
    Trig *g = (Trig *)o;
    (void)m;
    if (!strcmp(prop, "framePixelDelta")) { out_int(out, outsz, g->frame_pixel_delta); return 1; }
    if (!strcmp(prop, "sfxID")) { out_int(out, outsz, g->sfx_id); return 1; }
    return 0;
}

const ObjClass class_RTrigger = { "RTrigger", &class_OMAnimation, NULL, trig_set, trig_get, NULL };

/* new_RTrigger 00448614: RTrigger <aseq id> <z> */
static Obj *new_RTrigger(Msg *m) {
    int id = msg_next_int(m), z = msg_next_int(m);
    Trig *g = (Trig *)anim_create(&class_RTrigger, sizeof(Trig), id, USE_AO_COORDS, USE_AO_COORDS);
    if (!g) return NULL;
    g->a.t.ops = &trig_ops;
    g->a.t.movable = 1;          /* OMTrinket default; OMA turns it off */
    g->frame_pixel_delta = 5;
    g->press_frame = 1;
    g->sfx_id = -1;
    trinket_set_z(&g->a.t, z);
    LOGT("RTrigger %d: %d,%d %dx%d, %d frames\n", id, g->a.t.x, g->a.t.y, g->a.t.w, g->a.t.h, g->a.nsteps);
    return &g->a.t.obj;
}

/* ---------------- RAnimationTrigger ---------------- */

typedef struct AnimTrig {
    Obj obj;
    int fps;                 /* +0x14 */
    u32 next;                /* +0x18 */
    int running;             /* the task is in the app's task list */
    struct AnimTrig *next_run;
} AnimTrig;

static AnimTrig *g_atrigs;

static void atrig_unlink(AnimTrig *t) {
    AnimTrig **p;
    for (p = &g_atrigs; *p; p = &(*p)->next_run)
        if (*p == t) { *p = t->next_run; break; }
    t->next_run = NULL;
    t->running = 0;
}

static void atrig_destroy(Obj *o) { atrig_unlink((AnimTrig *)o); }

static int atrig_set(Obj *o, const char *prop, Msg *m, const char *value) {
    (void)m;
    if (!strcmp(prop, "framesPerSecond")) { ((AnimTrig *)o)->fps = atoi(value); return 1; }
    return 0;
}

static int atrig_get(Obj *o, const char *prop, Msg *m, char *out, int outsz) {
    (void)m;
    if (!strcmp(prop, "framesPerSecond")) { out_int(out, outsz, ((AnimTrig *)o)->fps); return 1; }
    return 0;
}

static int atrig_play(Obj *o, const char *method, Msg *m) {
    AnimTrig *t = (AnimTrig *)o;
    (void)m;
    if (!strcmp(method, "start")) {
        atrig_unlink(t);
        t->next_run = g_atrigs;
        g_atrigs = t;
        t->running = 1;
        t->next = plat_ticks_ms() + 1000 / (t->fps > 0 ? t->fps : 1);
        return 1;
    }
    if (!strcmp(method, "stop")) { atrig_unlink(t); return 1; }
    return 0;
}

const ObjClass class_RAnimationTrigger = { "RAnimationTrigger", NULL, atrig_destroy, atrig_set, atrig_get, atrig_play };

/* new_RAnimationTrigger 0041b57c: RAnimationTrigger [framesPerSecond], default 8 */
static Obj *new_RAnimationTrigger(Msg *m) {
    const char *a = msg_next(m);
    AnimTrig *t = (AnimTrig *)obj_new(&class_RAnimationTrigger, sizeof(AnimTrig));
    t->fps = a[0] ? atoi(a) : 8;
    return &t->obj;
}

void triggers_tick(u32 now) {
    AnimTrig *t = g_atrigs, *n;
    while (t) {
        n = t->next_run;
        if (!t->obj.dead && (int)(now - t->next) >= 0) {
            t->next += 1000 / (t->fps > 0 ? t->fps : 1);
            obj_fire(&t->obj, "newFrame");   /* may stop or drop this or other triggers */
            /* the list may have changed under us: restart from the head is unsafe (would fire twice);
               n is still valid unless it was unlinked, in which case its next_run is NULL */
            if (n && !n->running) n = NULL;
        }
        t = n;
    }
}

void trigger_register(void) {
    class_register("RTrigger", new_RTrigger);
    class_register("RAnimationTrigger", new_RAnimationTrigger);
}
