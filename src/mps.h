/* .mps scripts: compiled-file loader, symbol table and interpreter (notes\MPS_FORMAT.md; mps_Interpret 0047cd27). */
#ifndef CF4_MPS_H
#define CF4_MPS_H

#include "common.h"
#include "obj.h"

/* symbol kinds and value types */
enum { SK_VAR = 0, SK_LITERAL = 1, SK_INDEXED = 2, SK_PIPE = 3, SK_EXPR = 4 };
enum { ST_NONE = 0, ST_OBJECT = 1, ST_STRING = 2, ST_INT = 3, ST_FLOAT = 4 };

typedef struct Sym {
    int f0;        /* text length / operand count */
    char *name;    /* source text */
    char *str;     /* value text */
    int ref;       /* 0 owner of its object, 1 reference, -1 alias slot (RECEIVER) */
    int alias;     /* alias target index (ref == -1), or first array element */
    int arrmax;
    int kind;
    int type;
    int ival;
    double dval;
    Obj *obj;
    int nops;
    s16 *ops;
} Sym;

typedef struct { u8 op; s16 arg; } Instr;

typedef struct {
    s16 cur, dir, end, step, exitpc;
} ForFrame;

typedef struct Script {
    char name[64];
    int loaded;
    Instr *code;
    int ncode;
    s16 *words;
    int nwords;
    s16 stack[2048];   /* call return stack (+0x20) */
    int sp;            /* +0x778 */
    int pc;            /* +0x770 */
    int waiting;       /* +0x774 'wait' / 'pause' */
    int cond;          /* +0x77c */
    int saved_pc, saved_waiting, saved_sp, saved_cond; /* +0x780.. event save area */
    int in_event;      /* +0x758 */
    int event_calls;   /* +0x764 */
    int running;       /* +0x75c */
    int blocked;       /* +0x74c 'play obj m }' */
    int resumed;       /* +0x754 (suspend/resume) */
    int status;        /* +0x76c */
    ForFrame fors[64];
    int forsp;         /* +0x730 */
    /* idle / schedule (+0x734..+0x748) */
    int idle_pc, sched_pc, idle_count, sched_count, idle_limit, sched_limit;
} Script;

#define ST_STOPPED 0x14d
#define ST_YIELD   0x309

extern Script g_script;

void mps_init(void);
int  mps_load(const char *name);            /* reset the symbol table and load scripts\<name> */
void mps_request_switch(const char *name);   /* 'relay' from C code */
void mps_run_slice(int budget);              /* run the main thread */
int  mps_switch_pending(void);
void mps_do_pending_switch(void);
void mps_tick_timers(u32 now);               /* idle / schedule / pause */
/* run an event procedure now with RECEIVER = obj */
void mps_run_event(int pc, Obj *receiver, const char *tag);

/* RESULT */
void mps_set_result_int(int v);
void mps_set_result_str(const char *s);

/* symbol helpers used by commands (IntersectTest takes variable names) */
Obj *mps_lookup_object(const char *varname);
Obj *mps_take_object(const char *varname);
/* the name of the variable holding an object ('get RECEIVER name') */
const char *mps_object_var_name(Obj *o);
/* drop every symbol that refers to a dead object */
void mps_forget_object(Obj *o);

void mps_debug_dump_symbols(void);

#endif
