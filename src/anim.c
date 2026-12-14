#include "anim.h"
#include "sound.h"
#include "mps.h"
#include "platform.h"

int g_anim_sounds = 1;

const TrinketOps anim_ops = { anim_draw, anim_hit, anim_tick, NULL, NULL, NULL, NULL, NULL, NULL };

const ObjClass class_OMAnimation = { "OMAnimation", &class_OMTrinket, anim_destroy, anim_set, anim_get, anim_play_method };
const ObjClass class_RAnimation = { "RAnimation", &class_OMAnimation, NULL, NULL, NULL, NULL };

static int step_cel(const Anim *a, int i) {
    return (i >= 0 && i < a->nsteps) ? a->steps[i].cel : STEP_END;
}

void anim_apply_frame(Anim *a, int force) {
    int dx, dy, cel;
    if (!a->steps || a->frame < 0 || a->frame >= a->nsteps) return;
    cel = a->steps[a->frame].cel;
    if (cel < 0 || cel >= a->aseq->ncels) return;
    if (a->shown < 0 || a->shown >= a->nsteps) a->shown = a->frame;
    dx = a->steps[a->frame].x - a->steps[a->shown].x;
    dy = a->steps[a->frame].y - a->steps[a->shown].y;
    if (force || dx || dy || a->steps[a->shown].cel != cel || !a->cel) {
        const AseqCel *c = &a->aseq->cels[cel];
        int w = (a->draw_dir & 4) ? c->h : c->w, h = (a->draw_dir & 4) ? c->w : c->h;
        a->shown = a->frame;
        a->cel = c;
        a->t.x += dx;
        a->t.y += dy;
        a->t.w = w;
        a->t.h = h;
    }
}

void anim_set_sequence(Anim *a, int seq, int force) {
    if (!a->aseq || a->aseq->nseqs == 0) return;
    if (seq < 0) seq = 0;
    if (seq >= a->aseq->nseqs) seq = a->aseq->nseqs - 1;
    if (force || seq != a->seq) {
        int old_x = a->t.x - (a->steps && a->shown >= 0 && a->shown < a->nsteps ? a->steps[a->shown].x : 0);
        int old_y = a->t.y - (a->steps && a->shown >= 0 && a->shown < a->nsteps ? a->steps[a->shown].y : 0);
        a->seq = seq;
        a->steps = a->aseq->seqs[seq].steps;
        a->nsteps = a->aseq->seqs[seq].nsteps;
        a->frame = 0;
        a->shown = 0;
        /* keep the sequence origin: position = origin + step offset */
        a->t.x = old_x + (a->nsteps ? a->steps[0].x : 0);
        a->t.y = old_y + (a->nsteps ? a->steps[0].y : 0);
    }
}

/* anim_StartSequence: show the first cel; a sequence that starts with a pause point waits for 'play' */
static void anim_start_sequence(Anim *a) {
    int i = a->frame;
    while (i < a->nsteps && a->steps[i].cel < 0) i++;
    if (i < a->nsteps) {
        a->frame = i;
        anim_apply_frame(a, 1);
    }
    if (a->nsteps > 0 && a->steps[0].cel == STEP_PAUSE) a->state = AS_PAUSED;
}

/* rewind to the first step of the current sequence and show its first cel */
void anim_start(Anim *a) {
    a->frame = 0;
    a->state = AS_PLAYING;
    a->next_time = 0;
    anim_start_sequence(a);
}

void anim_init(Anim *a, Aseq *aseq, int x, int y) {
    int ox = x, oy = y;
    a->aseq = aseq;
    a->state = AS_PLAYING;
    a->stop_at = -1;
    a->sound_on = 1;
    a->fps = aseq ? aseq->fps : 0;
    if (aseq && aseq->nseqs > 0) {
        if (x == USE_AO_COORDS) ox = aseq->seqs[0].regX;
        if (y == USE_AO_COORDS) oy = aseq->seqs[0].regY;
    } else {
        if (x == USE_AO_COORDS) ox = 0;
        if (y == USE_AO_COORDS) oy = 0;
    }
    trinket_init(&a->t, &anim_ops, ox, oy, 0, 0, 0);
    a->seq = -1;
    a->t.x = ox; a->t.y = oy;
    if (aseq && aseq->nseqs > 0) {
        a->seq = 0;
        a->steps = aseq->seqs[0].steps;
        a->nsteps = aseq->seqs[0].nsteps;
        a->t.x = ox + (a->nsteps ? a->steps[0].x : 0);
        a->t.y = oy + (a->nsteps ? a->steps[0].y : 0);
        a->frame = a->shown = 0;
        anim_start_sequence(a);
    }
}

Anim *anim_create(const ObjClass *cls, size_t size, int aseq_id, int x, int y) {
    Aseq *aseq = aseq_get(aseq_id);
    Anim *a;
    if (!aseq) { LOGI("%s: ASEQ %d missing\n", cls->name, aseq_id); return NULL; }
    a = (Anim *)obj_new(cls, size);
    anim_init(a, aseq, x, y);
    trinket_attach(&a->t);
    return a;
}

void anim_set_frame(Anim *a, int frame) {
    if (frame < 0) frame = 0;
    if (frame >= a->nsteps) frame = a->nsteps - 1;
    a->frame = frame;
    anim_apply_frame(a, 0);
}

void anim_play(Anim *a) {
    if (a->state == AS_PAUSED) {
        a->state = AS_PLAYING;
        a->next_time = 0;
    }
}

/* OMAnimation::OnPlayFinished: with waitForSounds the report waits for the cue sounds to end */
static void anim_finished(Anim *a) {
    if (a->wait_sounds && a->sounds_pending > 0) { a->finish_pending = 1; return; }
    a->finish_pending = 0;
    if (a->on_finished) a->on_finished(a);
    if (!a->t.obj.dead) obj_fire(&a->t.obj, "paused");
}

static void anim_sound_done(void *ctx, int h) {
    Anim *a = ctx;
    (void)h;
    if (a->t.obj.dead) return;
    if (a->sounds_pending > 0) a->sounds_pending--;
    if (a->finish_pending && a->sounds_pending == 0) { anim_finished(a); if (a->t.obj.dead) return; }
    if (a->sound_wait && a->sounds_pending == 0) {
        a->sound_wait = 0;
        if (a->state == AS_PAUSED) { a->state = AS_PLAYING; a->next_time = 0; }
    }
}

/* one step of anim_Step: returns when a cel has been shown or the animation stopped */
static void anim_step(Anim *a, u32 now) {
    int show = 1, guard = 0;
    u32 delay = a->fps > 0 ? (u32)(1000 / a->fps) : 0;
    if (a->state != AS_PLAYING) return;
    if (now < a->next_time) return;
    if (a->fps == 0 && a->frame < a->nsteps && a->steps[a->frame].cel >= 0) delay = (u32)a->steps[a->frame].extra;
    a->next_time = (a->next_time && now - a->next_time < 200) ? a->next_time + delay : now + delay;
    while (guard++ < 1000) {
        int c = step_cel(a, a->frame);
        if (!show || c >= 0) {
            if (show) {
                anim_apply_frame(a, 0);
                if (a->on_frame) {
                    a->on_frame(a);
                    if (a->t.obj.dead) return;
                }
                /* anim_FireFrameNotify 004194e2: 'frameNotify' for every cel shown, with 'frame' on that step */
                if (a->frame_notify) {
                    LOGT("%s: frameNotify step %d (x %d)\n", a->t.obj.cls->name, a->frame, a->t.x);
                    obj_fire(&a->t.obj, "frameNotify");
                    if (a->t.obj.dead) return;
                }
                if (a->state != AS_PAUSED) a->frame++;
            }
            if (a->stop_at != -1 && a->frame == a->stop_at) { a->state = AS_PAUSED; a->stop_at = -1; }
            return;
        }
        if (c == STEP_SOUND) {
            if (a->sound_on && g_anim_sounds) {
                int h = snd_play(a->steps[a->frame].extra, 0, 100, anim_sound_done, a);
                if (h) {
                    a->sounds_pending++;
                    if (a->sound_sync) { a->sound_wait = 1; a->state = AS_PAUSED; show = 0; }
                }
            }
            a->frame++;
            continue;
        }
        if (c == STEP_PAUSE || c == STEP_LOOP || c == STEP_END) {
            if (c == STEP_END && a->loops == 0) {
                a->state = AS_STOPPED;
                trinket_set_visible(&a->t, 0);
                a->frame = 0;
                show = 0;
                continue;
            }
            if (c != STEP_PAUSE) {
                if (a->loops == 1) a->loops = 0;
                else {
                    a->frame = 0;
                    if (a->loops > 0) a->loops--;
                    obj_fire(&a->t.obj, "loop");
                    if (a->t.obj.dead) return;
                    continue;
                }
            }
            /* pause point */
            if (a->loops == 0) {
                a->state = AS_PAUSED;
                anim_finished(a);
                if (a->t.obj.dead) return;
            }
            if (c == STEP_PAUSE) { a->frame++; continue; }
            /* -2 on its last loop: hold the last cel */
            while (a->frame > 0) { a->frame--; if (a->steps[a->frame].cel >= 0) break; }
            show = 0;
            continue;
        }
        if (c <= STEP_EVENT_MAX) {
            a->param[0] = c;
            a->param[1] = a->steps[a->frame].x;
            a->param[2] = a->steps[a->frame].y;
            if (a->on_special) a->on_special(a);
            obj_fire(&a->t.obj, "special");
            if (a->t.obj.dead) return;
            a->frame++;
            show = a->state == AS_PLAYING;
            continue;
        }
        a->frame++; /* other commands are skipped */
    }
}

void anim_tick(Trinket *t, u32 now) {
    anim_step((Anim *)t, now);
}

void anim_draw(Trinket *t, u8 *fb, const ClipRect *clip) {
    Anim *a = (Anim *)t;
    if (!a->cel) return;
    g_cel_remap = a->remap;
    cel_draw(fb, SCREEN_W, SCREEN_W, SCREEN_H, a->cel, t->x, t->y, a->draw_dir, clip);
    g_cel_remap = NULL;
}

/* OMTrinket::anim_ReplaceColorAll */
void anim_replace_color(Anim *a, int from, int to) {
    int i;
    if (from < 0 || from > 255 || to < 0 || to > 255) return;
    if (!a->remap) { a->remap = xmalloc(256); for (i = 0; i < 256; i++) a->remap[i] = (u8)i; }
    a->remap[from] = (u8)to;
}

int anim_hit(Trinket *t, int x, int y) {
    Anim *a = (Anim *)t;
    if (x < t->x || y < t->y || x >= t->x + t->w || y >= t->y + t->h) return 0;
    return a->cel ? cel_hit(a->cel, x - t->x, y - t->y, a->draw_dir) : 1;
}

void anim_destroy(Obj *o) {
    Anim *a = (Anim *)o;
    snd_forget_ctx(a);
    trinket_destroy(o);
    aseq_release(a->aseq);
    a->aseq = NULL;
    free(a->remap);
    a->remap = NULL;
    a->cel = NULL;
}

int anim_set(Obj *o, const char *prop, Msg *m, const char *value) {
    Anim *a = (Anim *)o;
    int v = atoi(value);
    (void)m;
    if (!strcmp(prop, "sequence")) { anim_set_sequence(a, v - 1, 0); a->state = AS_PLAYING; a->next_time = 0; anim_start_sequence(a); return 1; }
    if (!strcmp(prop, "frame")) { anim_set_frame(a, v); return 1; }
    if (!strcmp(prop, "frameNotification")) { a->frame_notify = v != 0; return 1; }
    if (!strcmp(prop, "repeatCount")) { a->loops = v; return 1; }
    if (!strcmp(prop, "forever")) { a->loops = v ? -1 : 0; return 1; }
    if (!strcmp(prop, "framerate")) { a->fps = v; return 1; }
    if (!strcmp(prop, "soundOn")) { a->sound_on = v; return 1; }
    if (!strcmp(prop, "soundSync")) { a->sound_sync = v; return 1; }
    if (!strcmp(prop, "drawDirection")) {
        a->draw_dir = v & 7;
        if (a->cel) { a->t.w = (a->draw_dir & 4) ? a->cel->h : a->cel->w; a->t.h = (a->draw_dir & 4) ? a->cel->w : a->cel->h; }
        return 1;
    }
    return 0;
}

int anim_get(Obj *o, const char *prop, Msg *m, char *out, int outsz) {
    Anim *a = (Anim *)o;
    if (!strcmp(prop, "sequence")) { out_int(out, outsz, a->seq + 1); return 1; }
    if (!strcmp(prop, "frame")) { out_int(out, outsz, a->frame); return 1; }
    if (!strcmp(prop, "frameNotification")) { out_int(out, outsz, a->frame_notify); return 1; }
    if (!strcmp(prop, "frameCount")) { out_int(out, outsz, a->nsteps); return 1; }
    if (!strcmp(prop, "repeatCount")) { out_int(out, outsz, a->loops); return 1; }
    if (!strcmp(prop, "framerate")) { out_int(out, outsz, a->fps); return 1; }
    if (!strcmp(prop, "paused")) { out_int(out, outsz, a->state != AS_PLAYING); return 1; }
    if (!strcmp(prop, "param")) {
        int i = msg_next_int(m);
        out_int(out, outsz, (i >= 1 && i <= 3) ? a->param[i - 1] : 0);
        return 1;
    }
    if (!strcmp(prop, "drawDirection")) { out_int(out, outsz, a->draw_dir); return 1; }
    return 0;
}

int anim_play_method(Obj *o, const char *method, Msg *m) {
    Anim *a = (Anim *)o;
    (void)m;
    if (!strcmp(method, "play")) { if (a->state == AS_STOPPED) { a->state = AS_PAUSED; trinket_set_visible(&a->t, 1); } anim_play(a); return 1; }
    /* play_forever 0049314c: repeat count -1, then Play */
    if (!strcmp(method, "forever")) { a->loops = -1; if (a->state == AS_STOPPED) { a->state = AS_PAUSED; trinket_set_visible(&a->t, 1); } anim_play(a); return 1; }
    if (!strcmp(method, "pause") || !strcmp(method, "suspend")) { if (a->state == AS_PLAYING) a->state = AS_PAUSED; return 1; }
    if (!strcmp(method, "resume")) { anim_play(a); return 1; }
    if (!strcmp(method, "paint")) { return 1; }
    return 0;
}

/* ---------- RAnimation factory: RAnimation x y id | RAnimation id ---------- */

static Obj *new_RAnimation(Msg *m) {
    const char *a1 = msg_next(m), *a2 = msg_next(m), *a3 = msg_next(m);
    Anim *a;
    if (!a2[0]) a = anim_create(&class_RAnimation, sizeof(Anim), atoi(a1), USE_AO_COORDS, USE_AO_COORDS);
    else a = anim_create(&class_RAnimation, sizeof(Anim), atoi(a3), atoi(a1), atoi(a2));
    /* OMTrinket's constructor makes every trinket movable (the scenes turn it off for jeeps, characters...);
       location items are dragged to the backpack this way */
    if (a) a->t.movable = 1;
    return a ? &a->t.obj : NULL;
}

/* ---------- RPButton: frames 1 normal, 2 pressed, 3 disabled; 'hit' on release inside ---------- */

typedef struct {
    Anim a;
    int click_sound;
    int pressed;
} PButton;

static void pbutton_down(Trinket *t, int x, int y) {
    PButton *b = (PButton *)t;
    (void)x; (void)y;
    anim_set_frame(&b->a, 2);
    b->pressed = 1;
    if (b->click_sound > 0) snd_play(b->click_sound, 0, 100, NULL, NULL);
}

static void pbutton_up(Trinket *t, int x, int y) {
    PButton *b = (PButton *)t;
    anim_set_frame(&b->a, t->touchy ? 1 : 3);
    b->pressed = 0;
    if (anim_hit(t, x, y)) obj_fire(&t->obj, "hit");
}

static const TrinketOps pbutton_ops = { anim_draw, anim_hit, anim_tick, pbutton_down, pbutton_up, NULL, NULL, NULL, NULL };

static int pbutton_set(Obj *o, const char *prop, Msg *m, const char *value) {
    PButton *b = (PButton *)o;
    (void)m;
    if (!strcmp(prop, "enabled")) {
        int v = atoi(value);
        b->a.t.touchy = v ? 1 : 0;
        anim_set_frame(&b->a, v ? 1 : 3);
        return 1;
    }
    if (!strcmp(prop, "clickSoundID")) { b->click_sound = atoi(value); return 1; }
    if (!strcmp(prop, "playDelay")) return 1;
    return 0;
}

static int pbutton_get(Obj *o, const char *prop, Msg *m, char *out, int outsz) {
    PButton *b = (PButton *)o;
    (void)m;
    if (!strcmp(prop, "enabled")) { out_int(out, outsz, b->a.t.touchy); return 1; }
    if (!strcmp(prop, "clickSoundID")) { out_int(out, outsz, b->click_sound); return 1; }
    return 0;
}

const ObjClass class_RPButton = { "RPButton", &class_OMAnimation, NULL, pbutton_set, pbutton_get, NULL };

static Obj *new_RPButton(Msg *m) {
    const char *a1 = msg_next(m), *a2 = msg_next(m), *a3 = msg_next(m);
    int id, x, y;
    PButton *b;
    if (!a3[0]) { id = atoi(a1); x = y = USE_AO_COORDS; if (!a1[0]) return NULL; }
    else { id = atoi(a3); x = atoi(a1); y = atoi(a2); }
    b = (PButton *)anim_create(&class_RPButton, sizeof(PButton), id, x, y);
    if (!b) return NULL;
    b->a.t.ops = &pbutton_ops;
    b->a.state = AS_PAUSED;
    anim_set_frame(&b->a, 1);
    return &b->a.t.obj;
}

void anim_register(void) {
    class_register("RAnimation", new_RAnimation);
    class_register("OMAnimation", new_RAnimation);
    class_register("RPButton", new_RPButton);
}
