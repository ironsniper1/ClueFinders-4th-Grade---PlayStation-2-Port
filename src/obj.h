/* Script-visible objects: classes, messages (set/get/play), events. */
#ifndef CF4_OBJ_H
#define CF4_OBJ_H

#include "common.h"

typedef struct Obj Obj;

/* Arguments of a message: words already evaluated to text. msg_next returns "" past the end. */
typedef struct {
    int argc;
    const char **argv;
    int pos;
} Msg;
const char *msg_next(Msg *m);
int msg_next_int(Msg *m);
int msg_remaining(const Msg *m);

typedef struct ObjClass {
    const char *name;
    const struct ObjClass *base;
    void (*destroy)(Obj *o);                                              /* free class resources (not the Obj) */
    int (*set)(Obj *o, const char *prop, Msg *m, const char *value);    /* 1 = handled */
    int (*get)(Obj *o, const char *prop, Msg *m, char *out, int outsz); /* 1 = handled */
    int (*play)(Obj *o, const char *method, Msg *m);                    /* 1 = handled */
} ObjClass;

typedef struct EventBind {
    char name[32];
    int pc;                 /* first instruction of the procedure body */
    struct EventBind *next;
} EventBind;

struct Obj {
    const ObjClass *cls;
    EventBind *events;
    int dead;               /* dropped; memory is reclaimed at the next script switch */
    int id;                 /* serial number, for logs */
    char userData[128];     /* 'userData' property shared by all objects */
    Obj *next_all;          /* list of every live object */
};

/* Create an object: allocates 'size' bytes (>= sizeof(Obj)) zeroed, sets the class. */
Obj *obj_new(const ObjClass *cls, size_t size);
/* Drop: runs destroy, marks dead. */
void obj_drop(Obj *o);
/* Free dead objects (called between scripts). */
void obj_collect(void);
int obj_is_a(const Obj *o, const ObjClass *cls);

int obj_set(Obj *o, const char *prop, Msg *m, const char *value);
int obj_get(Obj *o, const char *prop, Msg *m, char *out, int outsz);
int obj_play(Obj *o, const char *method, Msg *m);

void obj_bind_event(Obj *o, const char *name, int pc);
void obj_unbind_event(Obj *o, const char *name);
int  obj_has_event(Obj *o, const char *name);
/* Fire a script event on the object (runs the bound procedure now). Returns 1 if a handler ran. */
int  obj_fire(Obj *o, const char *name);

/* class factories for 'x=RClass args' */
typedef Obj *(*obj_factory_fn)(Msg *m);
void class_register(const char *name, obj_factory_fn fn);
obj_factory_fn class_find(const char *name);

/* bare commands */
typedef void (*cmd_fn)(Msg *m);
void cmd_register(const char *name, cmd_fn fn);
cmd_fn cmd_find(const char *name);

/* helpers for property handlers */
void out_int(char *out, int outsz, int v);
void out_str(char *out, int outsz, const char *s);

#endif
