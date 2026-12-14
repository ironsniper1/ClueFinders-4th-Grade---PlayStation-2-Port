#include "obj.h"
#include "mps.h"

static Obj *g_all;
static int g_serial;

typedef struct Reg { char name[40]; void *fn; struct Reg *next; } Reg;
static Reg *g_classes, *g_cmds;

const char *msg_next(Msg *m) {
    if (!m || m->pos >= m->argc) return "";
    return m->argv[m->pos++];
}
int msg_next_int(Msg *m) { return atoi(msg_next(m)); }
int msg_remaining(const Msg *m) { return m ? m->argc - m->pos : 0; }

Obj *obj_new(const ObjClass *cls, size_t size) {
    Obj *o = xcalloc(1, size < sizeof(Obj) ? sizeof(Obj) : size);
    o->cls = cls;
    o->id = ++g_serial;
    o->next_all = g_all;
    g_all = o;
    return o;
}

int obj_is_a(const Obj *o, const ObjClass *cls) {
    const ObjClass *c;
    if (!o) return 0;
    for (c = o->cls; c; c = c->base)
        if (c == cls) return 1;
    return 0;
}

void obj_drop(Obj *o) {
    const ObjClass *c;
    EventBind *e, *n;
    if (!o || o->dead) return;
    o->dead = 1;
    for (c = o->cls; c; c = c->base)
        if (c->destroy) { c->destroy(o); break; }
    for (e = o->events; e; e = n) { n = e->next; free(e); }
    o->events = NULL;
}

void obj_collect(void) {
    Obj **pp = &g_all;
    while (*pp) {
        Obj *o = *pp;
        if (o->dead) { *pp = o->next_all; free(o); }
        else pp = &o->next_all;
    }
}

int obj_set(Obj *o, const char *prop, Msg *m, const char *value) {
    const ObjClass *c;
    if (!o || o->dead) return 0;
    for (c = o->cls; c; c = c->base) {
        int pos = m ? m->pos : 0;
        if (c->set && c->set(o, prop, m, value)) return 1;
        if (m) m->pos = pos;
    }
    if (!strcmp(prop, "userData")) { snprintf(o->userData, sizeof o->userData, "%s", value); return 1; }
    return 0;
}

int obj_get(Obj *o, const char *prop, Msg *m, char *out, int outsz) {
    const ObjClass *c;
    if (!o || o->dead) return 0;
    for (c = o->cls; c; c = c->base) {
        int pos = m ? m->pos : 0;
        if (c->get && c->get(o, prop, m, out, outsz)) return 1;
        if (m) m->pos = pos;
    }
    if (!strcmp(prop, "userData")) { out_str(out, outsz, o->userData); return 1; }
    return 0;
}

int obj_play(Obj *o, const char *method, Msg *m) {
    const ObjClass *c;
    if (!o || o->dead) return 0;
    for (c = o->cls; c; c = c->base) {
        int pos = m ? m->pos : 0;
        if (c->play && c->play(o, method, m)) return 1;
        if (m) m->pos = pos;
    }
    return 0;
}

void obj_bind_event(Obj *o, const char *name, int pc) {
    EventBind *e;
    for (e = o->events; e; e = e->next)
        if (!strcmp(e->name, name)) { e->pc = pc; return; }
    e = xcalloc(1, sizeof *e);
    snprintf(e->name, sizeof e->name, "%s", name);
    e->pc = pc;
    e->next = o->events;
    o->events = e;
}

void obj_unbind_event(Obj *o, const char *name) {
    EventBind **pp;
    for (pp = &o->events; *pp; pp = &(*pp)->next)
        if (!strcmp((*pp)->name, name)) { EventBind *e = *pp; *pp = e->next; free(e); return; }
}

int obj_has_event(Obj *o, const char *name) {
    EventBind *e;
    if (!o) return 0;
    for (e = o->events; e; e = e->next)
        if (!strcmp(e->name, name)) return 1;
    return 0;
}

int obj_fire(Obj *o, const char *name) {
    EventBind *e;
    if (!o || o->dead) return 0;
    for (e = o->events; e; e = e->next)
        if (!strcmp(e->name, name)) {
            LOGT("event %s.%s -> pc %d\n", o->cls->name, name, e->pc);
            mps_run_event(e->pc, o, NULL);
            return 1;
        }
    return 0;
}

static void reg_add(Reg **list, const char *name, void *fn) {
    Reg *r = xcalloc(1, sizeof *r);
    snprintf(r->name, sizeof r->name, "%s", name);
    r->fn = fn;
    r->next = *list;
    *list = r;
}
static void *reg_find(Reg *list, const char *name) {
    for (; list; list = list->next)
        if (!strcmp(list->name, name)) return list->fn;
    return NULL;
}

void class_register(const char *name, obj_factory_fn fn) { reg_add(&g_classes, name, (void *)fn); }
obj_factory_fn class_find(const char *name) { return (obj_factory_fn)reg_find(g_classes, name); }
void cmd_register(const char *name, cmd_fn fn) { reg_add(&g_cmds, name, (void *)fn); }
cmd_fn cmd_find(const char *name) { return (cmd_fn)reg_find(g_cmds, name); }

void out_int(char *out, int outsz, int v) { snprintf(out, (size_t)outsz, "%d", v); }
void out_str(char *out, int outsz, const char *s) { snprintf(out, (size_t)outsz, "%s", s ? s : ""); }
