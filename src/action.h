/* Queued actions (notes\CHARACTERS_SCENES.md): RQueue, RCompositeAction, RRandomAction and the
   factory-created actions (SoundAction, DelayAction, PropertyAction, ...). */
#ifndef CF4_ACTION_H
#define CF4_ACTION_H

#include "obj.h"

typedef struct Action Action;

typedef struct ActionOps {
    void (*start)(Action *a);
    void (*halt)(Action *a);
    void (*tick)(Action *a, u32 now);
    void (*child_done)(Action *a, Action *child);
    void (*release)(Action *a);       /* free type-specific resources */
} ActionOps;

struct Action {
    Obj obj;
    const ActionOps *ops;
    int active;
    int interruptible;
    Action *parent;
    Action *next;          /* sibling in the parent's list */
    Action *next_running;  /* list of ticking actions */
    /* containers */
    Action *children;
    Action *cur;
    int repeat, repeats_done;
    int pending;           /* composite: children still running */
};

extern const ObjClass class_Action;

void action_finish(Action *a);
void action_start(Action *a);
void action_halt(Action *a);
void actions_tick(u32 now);
/* create a factory action from 'add <Type> args...' */
Action *action_create(const char *type, Msg *m);
void actions_register(void);

#endif
