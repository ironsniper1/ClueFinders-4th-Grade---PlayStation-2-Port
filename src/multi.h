/* OMMultiTrinket: a trinket made of part trinkets (characters, dialogs, answers, maps).
   multi_AddPart 00414439: part z = owner z + dz; the owner's flags are passed on; the owner's bounds
   are the union of its parts (multi_RecalcBounds 00415f7d); hit testing asks the visible parts. */
#ifndef CF4_MULTI_H
#define CF4_MULTI_H

#include "trinket.h"

typedef struct Part {
    Trinket *t;
    int dz;
    int id;
    int shown;          /* the part's own visibility; drawn when the owner is visible too */
    int borrowed;       /* added by a script ('addTrinket'): its variable owns it, so removing the part only
                           unlinks it (multi_DeletePartEntry 00414b44, entry flag 0) */
    struct Part *next;
} Part;

typedef struct Multi {
    Trinket t;
    Part *parts;
    int parts_touchy;   /* parts take their own clicks (LapTrap buttons) instead of the owner */
} Multi;

extern const ObjClass class_OMMultiTrinket;
extern const TrinketOps multi_ops;

void multi_init(Multi *m, const TrinketOps *ops, int z);
Part *multi_add_part(Multi *m, Trinket *part, int dz, int id, int shown);
Part *multi_find(Multi *m, int id);
Trinket *multi_find_trinket(Multi *m, int id);
void multi_show_part(Multi *m, Part *p, int shown);
void multi_show_id(Multi *m, int id, int shown);
void multi_remove_id(Multi *m, int id);   /* drops the part objects */
void multi_recalc_bounds(Multi *m);

/* TrinketOps pieces for subclasses */
int  multi_hit(Trinket *t, int x, int y);
void multi_on_offset(Trinket *t, int dx, int dy);
void multi_on_visible(Trinket *t, int v);
void multi_on_z(Trinket *t, int z);
void multi_tick(Trinket *t, u32 now);
void multi_destroy(Obj *o);
int  multi_play(Obj *o, const char *method, Msg *m);
int  multi_get(Obj *o, const char *prop, Msg *m, char *out, int outsz);

#endif
