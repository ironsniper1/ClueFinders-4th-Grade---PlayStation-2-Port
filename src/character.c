/* RCharacter (RCharacter::RCharacter 0041ecf4, char_PlayAnim 0041fb92, char_Speak 0041fd18,
   char_OnAnimFinished 0041f486, char_RunDueFidget 0041f6f3, char_AddSpeechAnim 0041f2c2) and the
   CharacterAnimAction / CharacterSpeechAction queue actions.
   Parts: 1 = settle pose, 2 = the animation or speech playing, 3.. = fidgets (blinks, idles). */
#include "multi.h"
#include "anim.h"
#include "action.h"
#include "sound.h"
#include "mps.h"
#include "platform.h"

/* ---------- AUDIO.MAP: "AO: <aseq>  Sequence: <seq>  Sound: <wave>" (rsc_Init's shared speech list) ---------- */

typedef struct { s16 sound, aseq; int seq; } Speech;

static Speech *g_audiomap;
static int g_naudiomap, g_audiomap_loaded;

static void audiomap_load(void) {
    FILE *f;
    char line[128];
    int cap = 0;
    g_audiomap_loaded = 1;
    f = open_data_file("RSC", "AUDIO.MAP");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        int ao, seq, snd;
        if (sscanf(line, "AO: %d Sequence: %d Sound: %d", &ao, &seq, &snd) == 3) {
            if (g_naudiomap == cap) { cap = cap ? cap * 2 : 1024; g_audiomap = xrealloc(g_audiomap, (size_t)cap * sizeof(Speech)); }
            g_audiomap[g_naudiomap].sound = (s16)snd;
            g_audiomap[g_naudiomap].aseq = (s16)ao;
            g_audiomap[g_naudiomap].seq = seq;
            g_naudiomap++;
        }
    }
    fclose(f);
    LOGI("AUDIO.MAP: %d speech entries\n", g_naudiomap);
}

/* ---------- the character ---------- */

typedef struct Fidget {
    Anim *anim;
    int part_id;
    int hides_settle;
    struct Fidget *next;
    struct FGroup *grp;
} Fidget;

typedef struct FGroup {
    int id, min, max, no_repeat;
    u32 next_ms;
    Fidget *fidgets;
    int used_mask;   /* fidgets already played this round (no_repeat) */
    struct FGroup *next;
} FGroup;

typedef void (*char_done_fn)(void *ctx);

typedef struct Character {
    Multi m;
    int settle_id;
    FGroup *groups;
    Speech *speech;
    int nspeech, capspeech;
    int anim_part, speech_part, next_part_id;
    Fidget *cur_fidget;
    int paused, stay_visible, animate_settled;
    char_done_fn done;
    void *done_ctx;
    int cursor_up, cursor_down;
} Character;

static void char_part_finished(Anim *a);

static u32 fidget_delay_ms(FGroup *g) {
    int span = g->max - g->min;
    return (u32)(g->min + (span > 0 ? rand() % span : 0)) * 1000u;
}

static Anim *char_create_anim(Character *c, int id, int x, int y) {
    Anim *a = anim_create(&class_OMAnimation, sizeof(Anim), id, x, y);
    if (!a) return NULL;
    a->on_finished = char_part_finished;
    return a;
}

static void settle_apply(Character *c) {
    Trinket *t = multi_find_trinket(&c->m, 1);
    if (!t) return;
    if (c->animate_settled) { ((Anim *)t)->loops = -1; anim_play((Anim *)t); }
    else { ((Anim *)t)->state = AS_PAUSED; anim_start((Anim *)t); ((Anim *)t)->state = AS_PAUSED; }
}

static void char_stop_fidget(Character *c) {
    Fidget *f = c->cur_fidget;
    if (!f) return;
    c->cur_fidget = NULL;
    multi_show_id(&c->m, f->part_id, 0);
    if (f->anim && !f->anim->t.obj.dead) { f->anim->state = AS_PAUSED; anim_start(f->anim); f->anim->state = AS_PAUSED; }
    if (f->hides_settle) multi_show_id(&c->m, 1, 1);
    f->grp->next_ms = plat_ticks_ms() + fidget_delay_ms(f->grp);
}

static void char_finish_play(Character *c, int fire) {
    char_done_fn done = c->done;
    void *ctx = c->done_ctx;
    c->done = NULL;
    c->done_ctx = NULL;
    if (c->anim_part != -1) { multi_remove_id(&c->m, c->anim_part); c->anim_part = -1; }
    if (c->speech_part != -1) { multi_remove_id(&c->m, c->speech_part); c->speech_part = -1; }
    multi_show_id(&c->m, 1, 1);
    if (!c->stay_visible) trinket_set_visible(&c->m.t, 0);
    if (fire) {
        obj_fire(&c->m.t.obj, "finished");
        if (done) done(ctx);
    }
}

static void char_part_finished(Anim *a) {
    Character *c = (Character *)a->t.owner;
    if (!c || c->m.t.obj.dead) return;
    if (c->cur_fidget && c->cur_fidget->anim == a) { char_stop_fidget(c); return; }
    if ((c->anim_part != -1 && multi_find_trinket(&c->m, c->anim_part) == &a->t) ||
        (c->speech_part != -1 && multi_find_trinket(&c->m, c->speech_part) == &a->t))
        char_finish_play(c, 1);
}

static int char_busy(Character *c) { return c->anim_part != -1 || c->speech_part != -1; }

/* char_PlayAnim: play an animation once in place of the settle pose */
static int char_play_anim(Character *c, int id, int repeat, int stay, char_done_fn done, void *ctx) {
    Anim *a;
    if (char_busy(c)) { if (done) done(ctx); return 0; }
    if (c->cur_fidget) char_stop_fidget(c);
    a = char_create_anim(c, id, USE_AO_COORDS, USE_AO_COORDS);
    if (!a) { if (done) done(ctx); return 0; }
    multi_show_id(&c->m, 1, 0);
    a->loops = repeat;
    a->wait_sounds = 1;
    c->stay_visible = stay;
    c->done = done;
    c->done_ctx = ctx;
    c->anim_part = 2;
    multi_add_part(&c->m, &a->t, 0, 2, 1);
    anim_start(a);
    anim_play(a);
    return 1;
}

/* char_Speak: find the lip-sync sequence for the speech sound and play it (its SOUND step plays the voice) */
static int char_speak(Character *c, int sound, int stay, char_done_fn done, void *ctx) {
    int i;
    Speech *s = NULL;
    Anim *a;
    if (char_busy(c)) { if (done) done(ctx); return 0; }
    for (i = 0; i < c->nspeech; i++) if (c->speech[i].sound == sound) { s = &c->speech[i]; break; }
    if (!s) { LOGI("speech %d: no animation for this character\n", sound); if (done) done(ctx); return 0; }
    if (c->cur_fidget) char_stop_fidget(c);
    a = char_create_anim(c, s->aseq, USE_AO_COORDS, USE_AO_COORDS);
    if (!a) { if (done) done(ctx); return 0; }
    multi_show_id(&c->m, 1, 0);
    anim_set_sequence(a, s->seq, 0);
    a->loops = 1;
    a->wait_sounds = 1;
    c->stay_visible = stay;
    c->done = done;
    c->done_ctx = ctx;
    c->speech_part = 2;
    multi_add_part(&c->m, &a->t, 0, 2, 1);
    anim_start(a);
    anim_play(a);
    return 1;
}

/* RCharacter::play_stop: end the animation or speech without the done link */
static void char_stop(Character *c) {
    Trinket *t;
    if (!char_busy(c)) return;
    /* the voice is a SOUND cue of the lip-sync animation: it stops with it (interrupted speech) */
    if (c->speech_part != -1 && (t = multi_find_trinket(&c->m, c->speech_part)) != NULL) snd_stop_ctx(t);
    c->done = NULL;
    c->done_ctx = NULL;
    char_finish_play(c, 0);
}

static void char_add_speech(Character *c, int sound, int aseq, int seq) {
    if (c->nspeech == c->capspeech) { c->capspeech = c->capspeech ? c->capspeech * 2 : 16; c->speech = xrealloc(c->speech, (size_t)c->capspeech * sizeof(Speech)); }
    c->speech[c->nspeech].sound = (s16)sound;
    c->speech[c->nspeech].aseq = (s16)aseq;
    c->speech[c->nspeech].seq = seq;
    c->nspeech++;
}

/* char_AddSpeechAnim: entries from AUDIO.MAP, or else the sequences of the ASEQ that carry SOUND cues */
static void char_add_speech_anim(Character *c, int aseq) {
    int i, found = 0;
    if (!g_audiomap_loaded) audiomap_load();
    for (i = 0; i < g_naudiomap; i++)
        if (g_audiomap[i].aseq == aseq) { char_add_speech(c, g_audiomap[i].sound, aseq, g_audiomap[i].seq); found = 1; }
    if (!found) {
        Aseq *a = aseq_get(aseq);
        int s, k;
        if (!a) return;
        for (s = 0; s < a->nseqs; s++)
            for (k = 0; k < a->seqs[s].nsteps; k++)
                if (a->seqs[s].steps[k].cel == STEP_SOUND) char_add_speech(c, a->seqs[s].steps[k].extra, aseq, s);
        aseq_release(a);
    }
}

/* char_RunDueFidget, run from the character's tick */
static void char_run_fidgets(Character *c, u32 now) {
    FGroup *g;
    for (g = c->groups; g; g = g->next) if ((s32)(now - g->next_ms) >= 0) break;
    if (!g) return;
    if (!c->m.t.visible || char_busy(c) || c->cur_fidget || c->paused || !g->fidgets) {
        g->next_ms = now + fidget_delay_ms(g);
        return;
    } else {
        int n = 0, k;
        Fidget *f;
        for (f = g->fidgets; f; f = f->next) n++;
        if (g->no_repeat && g->used_mask == (1 << n) - 1) g->used_mask = 0;
        do { k = rand() % n; } while (g->no_repeat && (g->used_mask & (1 << k)) && g->used_mask != (1 << n) - 1);
        g->used_mask |= 1 << k;
        for (f = g->fidgets; k > 0; k--) f = f->next;
        if (!f->anim || f->anim->t.obj.dead) { g->next_ms = now + fidget_delay_ms(g); return; }
        c->cur_fidget = f;
        if (f->hides_settle) multi_show_id(&c->m, 1, 0);
        multi_show_id(&c->m, f->part_id, 1);
        anim_start(f->anim);
        anim_play(f->anim);
    }
}

static void char_tick(Trinket *t, u32 now) {
    Character *c = (Character *)t;
    multi_tick(t, now);
    char_run_fidgets(c, now);
}

static void char_on_visible(Trinket *t, int v) {
    Character *c = (Character *)t;
    if (c->cur_fidget) char_stop_fidget(c);
    multi_on_visible(t, v);
}

static const TrinketOps char_ops = { NULL, multi_hit, char_tick, NULL, NULL, NULL, multi_on_offset, char_on_visible, multi_on_z };

static void char_destroy(Obj *o) {
    Character *c = (Character *)o;
    FGroup *g, *gn;
    for (g = c->groups; g; g = gn) {
        Fidget *f, *fn;
        gn = g->next;
        for (f = g->fidgets; f; f = fn) { fn = f->next; free(f); }
        free(g);
    }
    c->groups = NULL;
    free(c->speech);
    c->speech = NULL;
    c->done = NULL;
    multi_destroy(o);
}

static int char_play(Obj *o, const char *method, Msg *m) {
    Character *c = (Character *)o;
    if (!strcmp(method, "addFidgetGroup")) {
        FGroup *g = xcalloc(1, sizeof *g), **pp;
        g->id = msg_next_int(m);
        g->min = msg_next_int(m);
        g->max = msg_next_int(m);
        g->no_repeat = msg_next_int(m);
        g->next_ms = plat_ticks_ms() + fidget_delay_ms(g);
        for (pp = &c->groups; *pp; pp = &(*pp)->next) {}
        *pp = g;
        return 1;
    }
    if (!strcmp(method, "addFidget")) {
        int gid = msg_next_int(m), id = msg_next_int(m), hides = msg_next_int(m);
        FGroup *g;
        Fidget *f, **pp;
        Anim *a;
        for (g = c->groups; g && g->id != gid; g = g->next) {}
        if (!g) return 1;
        a = char_create_anim(c, id, USE_AO_COORDS, USE_AO_COORDS);
        if (!a) return 1;
        f = xcalloc(1, sizeof *f);
        f->anim = a;
        f->hides_settle = hides;
        f->part_id = c->next_part_id++;
        f->grp = g;
        a->state = AS_PAUSED;
        multi_add_part(&c->m, &a->t, hides == 0, f->part_id, 0);
        for (pp = &g->fidgets; *pp; pp = &(*pp)->next) {}
        *pp = f;
        return 1;
    }
    if (!strcmp(method, "removeFidgetGroup")) {
        int gid = msg_next_int(m);
        FGroup **pp;
        for (pp = &c->groups; *pp; pp = &(*pp)->next)
            if ((*pp)->id == gid) {
                FGroup *g = *pp;
                Fidget *f, *fn;
                if (c->cur_fidget && c->cur_fidget->grp == g) char_stop_fidget(c);
                *pp = g->next;
                for (f = g->fidgets; f; f = fn) { fn = f->next; multi_remove_id(&c->m, f->part_id); free(f); }
                free(g);
                break;
            }
        return 1;
    }
    if (!strcmp(method, "addSpeechAnim")) { char_add_speech_anim(c, msg_next_int(m)); return 1; }
    if (!strcmp(method, "playAnim")) {
        int id = msg_next_int(m);
        const char *a2 = msg_next(m), *a3 = msg_next(m);
        char_play_anim(c, id, a2[0] ? atoi(a2) : 1, a3[0] ? atoi(a3) : 1, NULL, NULL);
        return 1;
    }
    if (!strcmp(method, "playSpeech")) {
        int id = msg_next_int(m);
        const char *a2 = msg_next(m);
        char_speak(c, id, a2[0] ? atoi(a2) : 1, NULL, NULL);
        return 1;
    }
    if (!strcmp(method, "stop")) { char_stop(c); return 1; }
    if (!strcmp(method, "pause") || !strcmp(method, "resume")) {
        Part *p;
        c->paused = method[0] == 'p';
        for (p = c->m.parts; p; p = p->next) {
            Anim *a = (Anim *)p->t;
            if (p->t->obj.dead || !obj_is_a(&p->t->obj, &class_OMAnimation)) continue;
            if (c->paused) { if (a->state == AS_PLAYING) a->state = AS_PAUSED; }
            else if (p->id >= 2 && p->shown) anim_play(a);
        }
        return 1;
    }
    if (!strcmp(method, "setAOCursor")) {
        c->cursor_up = c->m.t.cursor_up = msg_next_int(m);
        c->cursor_down = c->m.t.cursor_down = msg_next_int(m);
        return 1;
    }
    if (!strcmp(method, "hidePose") || !strcmp(method, "hideSettled")) { multi_show_id(&c->m, 1, 0); return 1; }
    if (!strcmp(method, "showPose")) { multi_show_id(&c->m, 1, 1); return 1; }
    return multi_play(o, method, m);
}

static int char_set(Obj *o, const char *prop, Msg *m, const char *value) {
    Character *c = (Character *)o;
    (void)m;
    if (!strcmp(prop, "animateSettled")) { c->animate_settled = atoi(value); settle_apply(c); return 1; }
    if (!strcmp(prop, "settlePoseID")) {
        Anim *a = char_create_anim(c, atoi(value), USE_AO_COORDS, USE_AO_COORDS);
        if (a) {
            int shown = multi_find(&c->m, 1) ? multi_find(&c->m, 1)->shown : 1;
            multi_remove_id(&c->m, 1);
            c->settle_id = atoi(value);
            multi_add_part(&c->m, &a->t, 0, 1, shown);
            settle_apply(c);
        }
        return 1;
    }
    if (!strcmp(prop, "enabled")) { c->m.t.touchy = atoi(value) != 0; return 1; }
    return 0;
}

static int char_get(Obj *o, const char *prop, Msg *m, char *out, int outsz) {
    Character *c = (Character *)o;
    (void)m;
    if (!strcmp(prop, "animateSettled")) { out_int(out, outsz, c->animate_settled); return 1; }
    if (!strcmp(prop, "settlePoseID")) { out_int(out, outsz, c->settle_id); return 1; }
    if (!strcmp(prop, "enabled")) { out_int(out, outsz, c->m.t.touchy); return 1; }
    return multi_get(o, prop, m, out, outsz);
}

static const ObjClass class_RCharacter = { "RCharacter", &class_OMMultiTrinket, char_destroy, char_set, char_get, char_play };

/* RCharacter settleID z  |  RCharacter settleID x y z */
static Obj *new_RCharacter(Msg *m) {
    int id = msg_next_int(m);
    const char *a2 = msg_next(m), *a3 = msg_next(m), *a4 = msg_next(m);
    int x = USE_AO_COORDS, y = USE_AO_COORDS, z;
    Character *c;
    Anim *a;
    if (!a3[0]) z = atoi(a2);
    else { x = atoi(a2); y = atoi(a3); z = atoi(a4); }
    c = (Character *)obj_new(&class_RCharacter, sizeof(Character));
    multi_init(&c->m, &char_ops, z);
    c->settle_id = id;
    c->anim_part = c->speech_part = -1;
    c->next_part_id = 3;
    c->stay_visible = 1;
    trinket_attach(&c->m.t);
    a = char_create_anim(c, id, x, y);
    if (a) {
        multi_add_part(&c->m, &a->t, 0, 1, 1);
        settle_apply(c);
    }
    return &c->m.t.obj;
}

/* ---------- queue actions ---------- */

typedef struct {
    Action a;
    Obj *character;
    int id, repeat, stay;
} CharAct;

static void charact_done(void *ctx) {
    Action *a = ctx;
    if (a && !a->obj.dead && a->active) action_finish(a);
}

static void charanim_start(Action *act) {
    CharAct *ca = (CharAct *)act;
    if (!ca->character || ca->character->dead) { action_finish(act); return; }
    char_play_anim((Character *)ca->character, ca->id, ca->repeat, ca->stay, charact_done, act);
}

static void charspeech_start(Action *act) {
    CharAct *ca = (CharAct *)act;
    if (!ca->character || ca->character->dead) { action_finish(act); return; }
    char_speak((Character *)ca->character, ca->id, 1, charact_done, act);
}

static void charact_halt(Action *act) {
    CharAct *ca = (CharAct *)act;
    if (ca->character && !ca->character->dead) {
        Character *c = (Character *)ca->character;
        if (c->done_ctx == act) char_stop(c);
    }
}

static const ActionOps charanim_ops = { charanim_start, charact_halt, NULL, NULL, charact_halt };
static const ActionOps charspeech_ops = { charspeech_start, charact_halt, NULL, NULL, charact_halt };

extern Action *action_new_public(const ActionOps *ops, size_t size, int interruptible);

/* CharacterAnimAction name animID [repeat] [stayVisible] [interruptible]
   CharacterSpeechAction name soundID [interruptible] */
Action *char_action_create(const char *type, Msg *m) {
    const char *var = msg_next(m);
    Obj *o = mps_lookup_object(var);
    CharAct *ca;
    if (!o || !obj_is_a(o, &class_RCharacter)) { LOGI("%s: %s is not a character\n", type, var); return NULL; }
    if (!strcmp(type, "CharacterAnimAction")) {
        const char *a2 = msg_next(m), *a3 = msg_next(m), *a4 = msg_next(m), *a5 = msg_next(m);
        ca = (CharAct *)action_new_public(&charanim_ops, sizeof(CharAct), a5[0] ? atoi(a5) : 1);
        ca->id = atoi(a2);
        ca->repeat = a3[0] ? atoi(a3) : 1;
        ca->stay = a4[0] ? atoi(a4) : 1;
    } else {
        const char *a2 = msg_next(m), *a3 = msg_next(m);
        ca = (CharAct *)action_new_public(&charspeech_ops, sizeof(CharAct), a3[0] ? atoi(a3) : 1);
        ca->id = atoi(a2);
    }
    ca->character = o;
    return &ca->a;
}

void character_register(void) {
    class_register("RCharacter", new_RCharacter);
}
