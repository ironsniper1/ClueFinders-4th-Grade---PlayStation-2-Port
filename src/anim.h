/* OMAnimation / RAnimation / RPButton: ASEQ sequence players (anim_Step 0048f2a7, ApplyFrame 0048edbe). */
#ifndef CF4_ANIM_H
#define CF4_ANIM_H

#include "trinket.h"

#define USE_AO_COORDS 11111

enum { AS_STOPPED = 0, AS_PLAYING = 1, AS_PAUSED = 2 };

typedef struct Anim {
    Trinket t;
    Aseq *aseq;
    int seq;                /* current sequence (0-based) */
    AseqStep *steps;
    int nsteps;
    int frame;              /* current step (+0x130) */
    int shown;              /* step on screen (+0x138) */
    const AseqCel *cel;
    int state;              /* +0x128 */
    u32 next_time;          /* +0x120 */
    int fps;                /* +0x10c */
    int loops;              /* repeat count +0xf0; -1 forever */
    int draw_dir;
    int sound_on, sound_sync;
    int stop_at;            /* +0x16c */
    int param[3];           /* last special event: code, x, y */
    int sound_wait;         /* waiting for a synced sound */
    int sounds_pending;
    int wait_sounds;        /* +0x148: report 'finished' only after the cue sounds end */
    int finish_pending;
    void (*on_finished)(struct Anim *a);   /* C link (+0x150) */
    void *finished_ctx;                    /* the link's target (PlayAnimAction) */
    void (*on_special)(struct Anim *a);
    int frame_notify;       /* frameNotification: fire 'frameNotify' for each cel */
    void (*on_frame)(struct Anim *a);      /* C frame link (anim_SetFrameNotify with a link: MoveXAction) */
    void *frame_ctx;
    u8 *remap;            /* replaced colours (anim_ReplaceColorAll), NULL = none */
} Anim;

extern const ObjClass class_OMAnimation, class_RAnimation, class_RPButton;

/* x/y = USE_AO_COORDS to use the sequence's registration point */
void anim_init(Anim *a, Aseq *aseq, int x, int y);
Anim *anim_create(const ObjClass *cls, size_t size, int aseq_id, int x, int y);
void anim_set_sequence(Anim *a, int seq, int force);
void anim_set_frame(Anim *a, int frame);
void anim_start(Anim *a);   /* back to the first step of the sequence (paused there if it starts with PAUSE) */
void anim_play(Anim *a);
void anim_apply_frame(Anim *a, int force);
void anim_tick(Trinket *t, u32 now);
void anim_draw(Trinket *t, u8 *fb, const ClipRect *clip);
int  anim_hit(Trinket *t, int x, int y);
void anim_destroy(Obj *o);
int  anim_set(Obj *o, const char *prop, Msg *m, const char *value);
int  anim_get(Obj *o, const char *prop, Msg *m, char *out, int outsz);
int  anim_play_method(Obj *o, const char *method, Msg *m);
void anim_replace_color(Anim *a, int from, int to);   /* every cel draws colour 'from' as 'to' */

extern const TrinketOps anim_ops;

/* global: sounds in animations (DAT_004f79bc) */
extern int g_anim_sounds;

#endif
