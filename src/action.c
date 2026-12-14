#include "action.h"
#include "sound.h"
#include "mps.h"
#include "anim.h"
#include "platform.h"

static Action *g_running;

static void action_destroy(Obj *o) {
    Action *a = (Action *)o, *c, *n;
    if (a->active && a->ops && a->ops->halt) a->ops->halt(a);
    a->active = 0;
    if (a->ops && a->ops->release) a->ops->release(a);
    for (c = a->children; c; c = n) { n = c->next; c->parent = NULL; obj_drop(&c->obj); }
    a->children = NULL;
    {
        Action **pp;
        for (pp = &g_running; *pp; pp = &(*pp)->next_running)
            if (*pp == a) { *pp = a->next_running; break; }
    }
}

const ObjClass class_Action = { "Action", NULL, action_destroy, NULL, NULL, NULL };

static void run_add(Action *a) {
    Action *r;
    for (r = g_running; r; r = r->next_running) if (r == a) return;
    a->next_running = g_running;
    g_running = a;
}
static void run_remove(Action *a) {
    Action **pp;
    for (pp = &g_running; *pp; pp = &(*pp)->next_running)
        if (*pp == a) { *pp = a->next_running; a->next_running = NULL; return; }
}

void action_finish(Action *a) {
    if (!a || a->obj.dead) return;
    a->active = 0;
    run_remove(a);
    if (a->parent && a->parent->ops && a->parent->ops->child_done) a->parent->ops->child_done(a->parent, a);
    else obj_fire(&a->obj, "finished");
}

void action_start(Action *a) {
    if (!a || a->obj.dead) return;
    a->active = 1;
    if (a->ops && a->ops->tick) run_add(a);
    if (a->ops && a->ops->start) a->ops->start(a);
    else action_finish(a);
}

void action_halt(Action *a) {
    if (!a || !a->active) return;
    if (a->ops && a->ops->halt) a->ops->halt(a);
    a->active = 0;
    run_remove(a);
}

void actions_tick(u32 now) {
    Action *a = g_running, *n;
    while (a) {
        n = a->next_running;
        if (a->active && !a->obj.dead && a->ops && a->ops->tick) a->ops->tick(a, now);
        a = n;
    }
}

static Action *action_new(const ActionOps *ops, size_t size, int interruptible) {
    Action *a = (Action *)obj_new(&class_Action, size < sizeof(Action) ? sizeof(Action) : size);
    a->ops = ops;
    a->interruptible = interruptible;
    return a;
}

Action *action_new_public(const ActionOps *ops, size_t size, int interruptible) { return action_new(ops, size, interruptible); }
Action *char_action_create(const char *type, Msg *m);

static int flag_arg(const char *s, int def) { return s[0] ? atoi(s) : def; }

/* The factories look the object up when the action is made (symtab_LookupByName in new_PropertyAction etc.):
   an indexed name such as "mouse.i" resolves with the index's value at that moment (OWS3 adds one per loop
   pass). Keep the object's own variable name; an unknown name is kept as it is and looked up at start. */
static void bind_var(char *dst, size_t n, const char *var) {
    Obj *o = mps_lookup_object(var);
    const char *name = o ? mps_object_var_name(o) : NULL;
    snprintf(dst, n, "%s", name ? name : var);
}

/* ---------- containers ---------- */

static void container_add(Action *c, Action *child) {
    Action **pp;
    child->parent = c;
    child->next = NULL;
    for (pp = &c->children; *pp; pp = &(*pp)->next) {}
    *pp = child;
}

static int container_count(Action *c) {
    int n = 0;
    Action *a;
    for (a = c->children; a; a = a->next) n++;
    return n;
}

static void container_clear(Action *c) {
    Action *a, *n;
    for (a = c->children; a; a = n) { n = a->next; a->parent = NULL; obj_drop(&a->obj); }
    c->children = NULL;
    c->cur = NULL;
}

static void container_halt(Action *c) {
    Action *a;
    for (a = c->children; a; a = a->next) if (a->active) action_halt(a);
    c->active = 0;
}

/* RQueue: children one after another */
static void queue_start(Action *q) {
    q->repeats_done = 0;
    q->cur = q->children;
    if (q->cur) action_start(q->cur);
    else action_finish(q);
}

static void queue_child_done(Action *q, Action *child) {
    if (!q->active || child != q->cur) return;
    q->cur = q->cur->next;
    if (!q->cur) {
        if (q->repeat == -1 || ++q->repeats_done < q->repeat) {
            q->cur = q->children;
            if (q->cur) { action_start(q->cur); return; }
        }
        action_finish(q);
        return;
    }
    action_start(q->cur);
}

static void queue_skipped_fixups(Action *from);

static void queue_halt(Action *q) {
    if (q->cur && q->cur->active) {
        if (!q->cur->interruptible) return; /* stays active: the script sees 'isActive' and gives up */
        action_halt(q->cur);
    }
    if (q->cur) queue_skipped_fixups(q->cur->next);
    q->active = 0;
}

static const ActionOps queue_ops = { queue_start, queue_halt, NULL, queue_child_done, NULL };

/* RCompositeAction: all children together */
static void comp_start(Action *c) {
    Action *a;
    c->pending = container_count(c);
    if (!c->pending) { action_finish(c); return; }
    for (a = c->children; a; a = a->next) action_start(a);
}
static void comp_child_done(Action *c, Action *child) {
    (void)child;
    if (!c->active) return;
    if (--c->pending <= 0) action_finish(c);
}
static const ActionOps comp_ops = { comp_start, container_halt, NULL, comp_child_done, NULL };

/* RRandomAction: one random child */
static void rand_start(Action *c) {
    int n = container_count(c), k;
    Action *a = c->children;
    if (!n) { action_finish(c); return; }
    k = rand() % n;
    while (k-- > 0) a = a->next;
    c->cur = a;
    action_start(a);
}
static void rand_child_done(Action *c, Action *child) {
    (void)child;
    if (c->active) action_finish(c);
}
static const ActionOps rand_ops = { rand_start, container_halt, NULL, rand_child_done, NULL };

static int cont_play(Obj *o, const char *method, Msg *m) {
    Action *c = (Action *)o;
    if (!strcmp(method, "add")) {
        const char *type = msg_next(m);
        Action *a = NULL;
        Obj *existing = mps_lookup_object(type);
        if (existing && obj_is_a(existing, &class_Action)) {
            a = (Action *)mps_take_object(type);
            if (a->parent) { LOGI("add %s: action already in a container\n", type); return 1; }
            container_add(c, a);
            return 1;
        }
        a = action_create(type, m);
        if (a) container_add(c, a);
        else LOGI("add %s: action not created\n", type);
        return 1;
    }
    if (!strcmp(method, "start")) { if (!c->active) action_start(c); return 1; }
    if (!strcmp(method, "halt")) {
        if (c->active && c->ops->halt) c->ops->halt(c);
        if (!c->active) run_remove(c);
        return 1;
    }
    if (!strcmp(method, "clear")) { action_halt(c); container_clear(c); return 1; }
    if (!strcmp(method, "pause") || !strcmp(method, "resume")) return 1;
    return 0;
}

static int cont_get(Obj *o, const char *prop, Msg *m, char *out, int outsz) {
    Action *c = (Action *)o;
    (void)m;
    if (!strcmp(prop, "actionCount")) { out_int(out, outsz, container_count(c)); return 1; }
    if (!strcmp(prop, "isActive")) { out_int(out, outsz, c->active); return 1; }
    if (!strcmp(prop, "isInterruptible")) { out_int(out, outsz, c->interruptible); return 1; }
    if (!strcmp(prop, "repeatCount")) { out_int(out, outsz, c->repeat); return 1; }
    return 0;
}

static int cont_set(Obj *o, const char *prop, Msg *m, const char *value) {
    Action *c = (Action *)o;
    (void)m;
    if (!strcmp(prop, "repeatCount")) { c->repeat = atoi(value); return 1; }
    return 0;
}

static const ObjClass class_RQueue = { "RQueue", &class_Action, NULL, cont_set, cont_get, cont_play };
static const ObjClass class_RCompositeAction = { "RCompositeAction", &class_Action, NULL, cont_set, cont_get, cont_play };
static const ObjClass class_RRandomAction = { "RRandomAction", &class_Action, NULL, cont_set, cont_get, cont_play };

static Obj *make_container(const ObjClass *cls, const ActionOps *ops, Msg *m) {
    Action *a = action_new(ops, sizeof(Action), 1);
    const char *a1 = msg_next(m), *a2 = msg_next(m);
    a->obj.cls = cls;
    a->repeat = a1[0] ? atoi(a1) : 1;
    if (a->repeat == 0) a->repeat = 1;
    a->interruptible = flag_arg(a2, 1);
    return &a->obj;
}
static Obj *new_RQueue(Msg *m) { return make_container(&class_RQueue, &queue_ops, m); }
static Obj *new_RCompositeAction(Msg *m) { return make_container(&class_RCompositeAction, &comp_ops, m); }
static Obj *new_RRandomAction(Msg *m) { return make_container(&class_RRandomAction, &rand_ops, m); }

/* ---------- SoundAction id [a b] ---------- */

typedef struct { Action a; int id; int handle; } SoundAct;

static void sound_done(void *ctx, int h) {
    SoundAct *s = ctx;
    (void)h;
    if (s->a.obj.dead) return;
    s->handle = 0;
    if (s->a.active) action_finish(&s->a);
}
static void sound_start(Action *a) {
    SoundAct *s = (SoundAct *)a;
    s->handle = s->id > 0 ? snd_play(s->id, 0, 100, sound_done, s) : 0;
    if (!s->handle) action_finish(a);
}
static void sound_halt(Action *a) {
    SoundAct *s = (SoundAct *)a;
    if (s->handle) { snd_forget_ctx(s); snd_stop(s->handle); s->handle = 0; }
}
static void sound_release(Action *a) { sound_halt(a); snd_forget_ctx(a); }
static const ActionOps sound_ops = { sound_start, sound_halt, NULL, NULL, sound_release };

/* ---------- DelayAction ms | RandomDelayAction min max ---------- */

typedef struct { Action a; int delay, min, max; u32 start; } DelayAct;
static void delay_start(Action *a) {
    DelayAct *d = (DelayAct *)a;
    if (d->max > d->min) d->delay = d->min + rand() % (d->max - d->min + 1);
    d->start = plat_ticks_ms();
}
static void delay_tick(Action *a, u32 now) {
    DelayAct *d = (DelayAct *)a;
    if (now - d->start >= (u32)d->delay) action_finish(a);
}
static const ActionOps delay_ops = { delay_start, NULL, delay_tick, NULL, NULL };

/* ---------- PropertyAction obj prop value | VerbAction obj flag verb args... ---------- */

typedef struct { Action a; char var[64]; char prop[64]; char value[256]; char args[8][128]; int nargs; } PropAct;
static void prop_start(Action *a) {
    PropAct *p = (PropAct *)a;
    Obj *o = mps_lookup_object(p->var);
    if (o) {
        Msg m = { 0, NULL, 0 };
        obj_set(o, p->prop, &m, p->value);
    } else LOGI("PropertyAction: no object %s\n", p->var);
    action_finish(a);
}
static const ActionOps prop_ops = { prop_start, NULL, NULL, NULL, NULL };

/* Port fix (not in the original): CWS3 slides a new sled in with
     AnimAction kSledInID ... / PropertyAction "sled" "visible" kTrue
   and picking up a word during the slide interrupts the queue, so the original skips the second step and the
   sled stays hidden for the whole puzzle. When a halted queue skips that step, it is applied anyway. */
static void queue_skipped_fixups(Action *from) {
    Action *a;
    for (a = from; a; a = a->next) {
        PropAct *p = (PropAct *)a;
        Obj *o;
        if (a->ops != &prop_ops || strcmp(p->var, "sled") || !str_ieq(p->prop, "visible") || !atoi(p->value)) continue;
        if ((o = mps_lookup_object(p->var))) {
            Msg m = { 0, NULL, 0 };
            obj_set(o, p->prop, &m, p->value);
        }
    }
}

static void verb_start(Action *a) {
    PropAct *p = (PropAct *)a;
    Obj *o = mps_lookup_object(p->var);
    if (o) {
        const char *argv[8];
        Msg m;
        int i;
        for (i = 0; i < p->nargs; i++) argv[i] = p->args[i];
        m.argc = p->nargs; m.argv = argv; m.pos = 0;
        if (!obj_play(o, p->prop, &m)) LOGI("VerbAction: %s.%s not handled\n", o->cls->name, p->prop);
    } else LOGI("VerbAction: no object %s\n", p->var);
    action_finish(a);
}
static const ActionOps verb_ops = { verb_start, NULL, NULL, NULL, NULL };

/* ---------- AnimAction id [x y] z ? [interruptible] ---------- */

typedef struct { Action a; int id, x, y, z, keep; Anim *anim; } AnimAct;
static void animact_tick(Action *a, u32 now) {
    AnimAct *s = (AnimAct *)a;
    (void)now;
    if (!s->anim || s->anim->t.obj.dead) { action_finish(a); return; }
    if (s->anim->state != AS_PLAYING) {
        if (!s->keep) { obj_drop(&s->anim->t.obj); s->anim = NULL; }
        action_finish(a);
    }
}
static void animact_start(Action *a) {
    AnimAct *s = (AnimAct *)a;
    s->anim = anim_create(&class_RAnimation, sizeof(Anim), s->id, s->x, s->y);
    if (!s->anim) { action_finish(a); return; }
    trinket_set_z(&s->anim->t, s->z);
    s->anim->state = AS_PLAYING;
    s->anim->next_time = 0;
}
static void animact_halt(Action *a) {
    AnimAct *s = (AnimAct *)a;
    if (s->anim && !s->anim->t.obj.dead) obj_drop(&s->anim->t.obj);
    s->anim = NULL;
}
static const ActionOps animact_ops = { animact_start, animact_halt, animact_tick, NULL, animact_halt };

/* ---------- PlayAnimAction name [flag] (new_PlayAnimAction 00407a04) ----------
   Start links the animation's finish to the action and plays it (slot 0x144 = script 'play');
   the action finishes when the animation does (playAnim_OnAnimDone); Halt unlinks and stops it. */

typedef struct { Action a; char var[64]; Anim *anim; } PlayAnimAct;
static void playanim_unlink(PlayAnimAct *p) {
    if (p->anim && !p->anim->t.obj.dead && p->anim->finished_ctx == p) { p->anim->on_finished = NULL; p->anim->finished_ctx = NULL; }
}
static void playanim_done(Anim *an) {
    PlayAnimAct *p = an->finished_ctx;
    an->on_finished = NULL; an->finished_ctx = NULL;
    if (p && p->a.active) { p->anim = NULL; action_finish(&p->a); }
}
static void playanim_start(Action *a) {
    PlayAnimAct *p = (PlayAnimAct *)a;
    Obj *o = mps_lookup_object(p->var);
    Msg m = { 0, NULL, 0 };
    if (!o || !obj_is_a(o, &class_OMAnimation)) { LOGI("PlayAnimAction: no animation %s\n", p->var); action_finish(a); return; }
    p->anim = (Anim *)o;
    p->anim->on_finished = playanim_done;
    p->anim->finished_ctx = p;
    obj_play(o, "play", &m);
}
static void playanim_tick(Action *a, u32 now) {
    PlayAnimAct *p = (PlayAnimAct *)a;
    (void)now;
    if (p->anim && p->anim->t.obj.dead) { p->anim = NULL; action_finish(a); }
}
static void playanim_halt(Action *a) {
    PlayAnimAct *p = (PlayAnimAct *)a;
    playanim_unlink(p);
    if (p->anim && !p->anim->t.obj.dead && p->anim->state == AS_PLAYING) p->anim->state = AS_PAUSED;
    p->anim = NULL;
}
static void playanim_release(Action *a) { PlayAnimAct *p = (PlayAnimAct *)a; playanim_unlink(p); p->anim = NULL; }
static const ActionOps playanim_ops = { playanim_start, playanim_halt, playanim_tick, NULL, playanim_release };

/* ---------- MoveXAction / MoveYAction anim trinket start vel accel end [flag] (new_MoveXAction 00411f33) ----------
   Start plays the animation (a conveyor belt, the water) and puts the trinket at 'start'; each cel the animation
   shows moves it: pos += vel, vel += accel (moveX_Step 004122fb). When pos passes 'end' the action halts and
   finishes. Halt (004122b2) pauses the animation, unhooks it and puts the trinket at 'end'. Both objects are bound
   when the action is made, as the original does (symtab_LookupByName). */

typedef struct { Action a; Anim *anim; Trinket *trk; int axis_y, pos, start, end, vel, vel0, accel; } MoveAct;

static int move_alive(Obj *o) { return o && !o->dead; }
static void move_set(MoveAct *mv, int v) {
    if (!move_alive(&mv->trk->obj)) return;
    if (mv->axis_y) trinket_move_to(mv->trk, mv->trk->x, v);
    else trinket_move_to(mv->trk, v, mv->trk->y);
}
static void move_unhook(MoveAct *mv) {
    if (mv->anim && move_alive(&mv->anim->t.obj) && mv->anim->frame_ctx == mv) { mv->anim->on_frame = NULL; mv->anim->frame_ctx = NULL; }
}
static void move_halt(Action *a) {
    MoveAct *mv = (MoveAct *)a;
    move_unhook(mv);
    if (mv->anim && move_alive(&mv->anim->t.obj) && mv->anim->state == AS_PLAYING) mv->anim->state = AS_PAUSED;
    if (mv->trk) move_set(mv, mv->end);
}
static void move_step(Anim *an) {
    MoveAct *mv = an->frame_ctx;
    if (!mv || !mv->a.active) return;
    if (!move_alive(&mv->trk->obj)) { move_halt(&mv->a); action_finish(&mv->a); return; }
    mv->pos += mv->vel;
    mv->vel += mv->accel;
    if ((mv->start < mv->end && mv->pos > mv->end) || (mv->end < mv->start && mv->pos < mv->end)) {
        move_halt(&mv->a);
        action_finish(&mv->a);
        return;
    }
    move_set(mv, mv->pos);
}
static void move_start(Action *a) {
    MoveAct *mv = (MoveAct *)a;
    Msg m = { 0, NULL, 0 };
    if (!mv->anim || !mv->trk || !move_alive(&mv->anim->t.obj) || !move_alive(&mv->trk->obj)) { action_finish(a); return; }
    mv->vel = mv->vel0;
    mv->anim->on_frame = move_step;
    mv->anim->frame_ctx = mv;
    obj_play(&mv->anim->t.obj, "play", &m);
    mv->pos = mv->start;
    move_set(mv, mv->pos);
}
static void move_release(Action *a) { move_unhook((MoveAct *)a); }
static const ActionOps move_ops = { move_start, move_halt, NULL, NULL, move_release };

static Action *move_create(Msg *m, int axis_y) {
    const char *an = msg_next(m), *tn = msg_next(m), *s = msg_next(m), *v = msg_next(m), *ac = msg_next(m);
    const char *e = msg_next(m), *flag = msg_next(m);
    Obj *ao = mps_lookup_object(an), *to = mps_lookup_object(tn);
    MoveAct *mv;
    if (!ao || !to || !e[0]) { LOGI("Move%sAction: no %s / %s\n", axis_y ? "Y" : "X", an, tn); return NULL; }
    if (!obj_is_a(ao, &class_OMAnimation) || !obj_is_a(to, &class_OMTrinket)) { LOGI("Move%sAction: bad objects\n", axis_y ? "Y" : "X"); return NULL; }
    mv = (MoveAct *)action_new(&move_ops, sizeof(MoveAct), flag_arg(flag, 1));
    mv->anim = (Anim *)ao;
    mv->trk = (Trinket *)to;
    mv->axis_y = axis_y;
    mv->start = atoi(s); mv->vel0 = atoi(v); mv->accel = atoi(ac); mv->end = atoi(e);
    return &mv->a;
}

/* ---------- placeholders that finish at once ---------- */

static void empty_start(Action *a) { action_finish(a); }
static const ActionOps empty_ops = { empty_start, NULL, NULL, NULL, NULL };

Action *action_create(const char *type, Msg *m) {
    if (!strcmp(type, "SoundAction")) {
        const char *a1 = msg_next(m), *a2 = msg_next(m), *a3 = msg_next(m);
        SoundAct *s;
        if (!a1[0]) return NULL;
        s = (SoundAct *)action_new(&sound_ops, sizeof(SoundAct), flag_arg(a3, 1));
        s->id = atoi(a1);
        (void)a2;
        return &s->a;
    }
    if (!strcmp(type, "DelayAction")) {
        const char *a1 = msg_next(m), *a2 = msg_next(m);
        DelayAct *d;
        if (!a1[0]) return NULL;
        d = (DelayAct *)action_new(&delay_ops, sizeof(DelayAct), flag_arg(a2, 1));
        d->delay = atoi(a1);
        return &d->a;
    }
    if (!strcmp(type, "RandomDelayAction")) {
        const char *a1 = msg_next(m), *a2 = msg_next(m), *a3 = msg_next(m);
        DelayAct *d = (DelayAct *)action_new(&delay_ops, sizeof(DelayAct), flag_arg(a3, 1));
        d->min = atoi(a1); d->max = atoi(a2);
        return &d->a;
    }
    if (!strcmp(type, "PropertyAction")) {
        const char *var = msg_next(m), *prop = msg_next(m), *val = msg_next(m), *a4 = msg_next(m);
        PropAct *p = (PropAct *)action_new(&prop_ops, sizeof(PropAct), flag_arg(a4, 1));
        bind_var(p->var, sizeof p->var, var);
        snprintf(p->prop, sizeof p->prop, "%s", prop);
        snprintf(p->value, sizeof p->value, "%s", val);
        return &p->a;
    }
    if (!strcmp(type, "VerbAction")) {
        const char *var = msg_next(m), *flag = msg_next(m), *verb = msg_next(m);
        PropAct *p = (PropAct *)action_new(&verb_ops, sizeof(PropAct), flag_arg(flag, 1));
        bind_var(p->var, sizeof p->var, var);
        snprintf(p->prop, sizeof p->prop, "%s", verb);
        while (msg_remaining(m) > 0 && p->nargs < 8) snprintf(p->args[p->nargs++], sizeof p->args[0], "%s", msg_next(m));
        return &p->a;
    }
    if (!strcmp(type, "AnimAction")) {
        const char *a[6];
        int i, n = 0;
        AnimAct *s;
        for (i = 0; i < 6; i++) { a[i] = msg_next(m); if (a[i][0]) n = i + 1; }
        if (n < 2) return NULL;
        s = (AnimAct *)action_new(&animact_ops, sizeof(AnimAct), 1);
        s->id = atoi(a[0]);
        if (n >= 5) { s->x = atoi(a[1]); s->y = atoi(a[2]); s->z = atoi(a[3]); s->keep = atoi(a[4]); if (n == 6) s->a.interruptible = atoi(a[5]); }
        else { s->x = s->y = USE_AO_COORDS; s->z = atoi(a[1]); s->keep = atoi(a[2]); if (n == 4) s->a.interruptible = atoi(a[3]); }
        return &s->a;
    }
    if (!strcmp(type, "PlayAnimAction")) {
        const char *var = msg_next(m), *flag = msg_next(m);
        PlayAnimAct *p;
        if (!var[0]) return NULL;
        p = (PlayAnimAct *)action_new(&playanim_ops, sizeof(PlayAnimAct), flag_arg(flag, 1));
        bind_var(p->var, sizeof p->var, var);
        return &p->a;
    }
    if (!strcmp(type, "CharacterAnimAction") || !strcmp(type, "CharacterSpeechAction")) return char_action_create(type, m);
    if (!strcmp(type, "MapAction")) { Action *map_action_create(Msg *m); return map_action_create(m); }
    if (!strcmp(type, "MoveXAction")) return move_create(m, 0);
    if (!strcmp(type, "MoveYAction")) return move_create(m, 1);
    if (!strcmp(type, "MovieAction")) { Action *movie_action_create(Msg *m); return movie_action_create(m); }
    if (!strcmp(type, "EmptyAction")) {
        const char *a1 = msg_next(m);
        return action_new(&empty_ops, sizeof(Action), flag_arg(a1, 1));
    }
    LOGI("action %s not implemented yet (finishes at once)\n", type);
    return action_new(&empty_ops, sizeof(Action), 1);
}

void actions_register(void) {
    class_register("RQueue", new_RQueue);
    class_register("RCompositeAction", new_RCompositeAction);
    class_register("RRandomAction", new_RRandomAction);
}
