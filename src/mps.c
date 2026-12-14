/* Script interpreter. Follows mps_Interpret (0047cd27), expr_Evaluate / expr_ApplyOperator (00479641 /
   00479d3f), sym_GetText (004798d2), sym_AssignValue (004794e2) and friends. */
#include "mps.h"
#include "platform.h"
#include <ctype.h>
#include <math.h>

#define TXT 1024

Script g_script;

static Sym **g_syms;
static int g_nsyms, g_capsyms;
static char g_pending[256];
static int g_pending_switch;      /* 1 = load g_pending, 2 = pop scene */
static char *g_scene_stack[32];
static int g_scene_sp;
static u32 g_pause_until;
static int g_exec_depth;
int g_quit_requested;

/* events raised while the interpreter is busy run after the current instruction */
typedef struct { int pc; Obj *recv; char tag[16]; } PendingEvent;
static PendingEvent g_evq[64];
static int g_evq_n;

/* ---------- symbol table ---------- */

static Sym *sym_new(void) {
    Sym *s = xcalloc(1, sizeof *s);
    s->f0 = -1;
    s->ref = 1;
    s->type = ST_STRING;
    return s;
}

static void sym_free(Sym *s) {
    if (!s) return;
    free(s->name);
    free(s->str);
    free(s->ops);
    free(s);
}

static int symtab_add(Sym *s) {
    if (g_nsyms == g_capsyms) {
        g_capsyms = g_capsyms ? g_capsyms * 2 : 1024;
        g_syms = xrealloc(g_syms, (size_t)g_capsyms * sizeof(Sym *));
    }
    g_syms[g_nsyms] = s;
    return g_nsyms++;
}

static Sym *sym_get(int i) { return (i >= 0 && i < g_nsyms) ? g_syms[i] : NULL; }

static void sym_set_str(Sym *s, const char *t) {
    free(s->str);
    s->str = t ? xstrdup(t) : NULL;
}

static void symtab_builtins(void) {
    Sym *s;
    /* SYSTEM (value "WIN"), RECEIVER (alias slot), RESULT */
    s = sym_new(); s->name = xstrdup("SYSTEM"); s->kind = SK_VAR; s->type = ST_STRING; s->ref = 1; sym_set_str(s, "WIN"); s->f0 = 3; symtab_add(s);
    s = sym_new(); s->name = xstrdup("RECEIVER"); s->kind = SK_VAR; s->type = ST_NONE; s->ref = -1; symtab_add(s);
    s = sym_new(); s->name = xstrdup("RESULT"); s->kind = SK_VAR; s->type = ST_NONE; s->ref = 0; symtab_add(s);
}

/* index of a symbol by name (symtab_IndexOf): -1 when missing */
static int symtab_index_of(const char *name) {
    int i;
    for (i = 0; i < g_nsyms; i++)
        if (g_syms[i]->name && strcmp(g_syms[i]->name, name) == 0) return i;
    return -1;
}

/* symtab_FindOrCreateKind */
static int symtab_find_or_create(const char *name, int kind) {
    int i;
    Sym *s;
    for (i = 0; i < g_nsyms; i++)
        if (g_syms[i]->kind == kind && g_syms[i]->name && strcmp(g_syms[i]->name, name) == 0) return i;
    s = sym_new();
    s->name = xstrdup(name);
    s->kind = kind;
    s->type = ST_NONE;
    s->ref = 0;
    return symtab_add(s);
}

static void sym_release(Sym *s, int destroy) {
    if (s->type == ST_OBJECT) {
        if (s->ref == 0 && destroy) {
            if (s->obj && !s->obj->dead) {
                Obj *o = s->obj;
                s->obj = NULL;
                obj_drop(o);
            }
        } else if (s->ref != -1) {
            s->ref = 0;
        }
        s->obj = NULL;
    }
}

static void symtab_clear(void) {
    int i;
    for (i = 0; i < g_nsyms; i++) sym_release(g_syms[i], 1);
    for (i = 0; i < g_nsyms; i++) sym_free(g_syms[i]);
    g_nsyms = 0;
    symtab_builtins();
}

static void make_int_if_whole(Sym *s) {
    if (s->type == ST_FLOAT && s->f0 < 11 && s->dval <= 2e9 && s->dval >= -2e9) {
        int v = (int)s->dval;
        if ((double)v == s->dval) { s->ival = v; s->type = ST_INT; }
    }
}

/* sym_AssignValue: len -1 normal, -2 clear (untyped), -3 clear without destroying an owned object */
static void sym_assign_value(Sym *s, const char *text, int len) {
    char buf[64];
    if (!s || s->kind != SK_VAR) return;
    if (s->ref == -1 && s->alias != 0) {
        sym_assign_value(sym_get(s->alias), text, len);
        if (len < -1) s->alias = 0;
        return;
    }
    sym_release(s, len != -3);
    if (!text) {
        if (len < -1) s->type = ST_NONE;
        if (s->type == ST_NONE) { s->f0 = -1; sym_set_str(s, NULL); }
        else {
            if (s->type == ST_INT) snprintf(buf, sizeof buf, "%ld", (long)s->ival);
            else if (s->type == ST_FLOAT) snprintf(buf, sizeof buf, "%.15g", s->dval);
            else buf[0] = 0;
            s->f0 = (int)strlen(buf);
            sym_set_str(s, buf);
        }
    } else {
        char c;
        s->f0 = (int)strlen(text);
        sym_set_str(s, text);
        c = s->str[0];
        if ((c >= '0' && c <= '9') || c == '.' || c == '-' || c == '+') {
            s->dval = 0;
            sscanf(s->str, "%lf", &s->dval);
            s->type = ST_FLOAT;
            make_int_if_whole(s);
        } else {
            s->type = ST_STRING;
        }
    }
}

static void sym_set_object(Sym *s, Obj *o) {
    if (s->ref == -1 && s->alias != 0) { sym_set_object(sym_get(s->alias), o); return; }
    if (s->type == ST_OBJECT && s->obj == o) return;
    sym_release(s, 1);
    s->obj = o;
    if (!o) { sym_assign_value(s, NULL, -2); return; }
    s->type = ST_OBJECT;
    s->f0 = 1;
    sym_set_str(s, "?");
}

static void sym_set_int(Sym *s, int v) {
    sym_release(s, 1);
    s->ival = v;
    s->type = ST_INT;
    sym_assign_value(s, NULL, -1);
}

static void sym_set_double(Sym *s, double v) {
    sym_release(s, 1);
    s->dval = v;
    s->type = ST_FLOAT;
    s->f0 = 0;
    make_int_if_whole(s);
    sym_assign_value(s, NULL, -1);
}

static int sym_text(Sym *s, char *out);

/* kind 2: "base.part1.part2" built from the operand values; the symbol is created when missing */
static int resolve_indexed(Sym *s) {
    char name[TXT];
    int n = 0, i;
    const char *p = s->name;
    while (*p && *p != '.' && n < TXT - 1) name[n++] = *p++;
    for (i = 0; i < s->f0 && i < s->nops; i++) {
        char v[TXT];
        int len;
        Sym *o = sym_get(s->ops[i]);
        if (!o) continue;
        sym_text(o, v);
        len = (int)strlen(v);
        if (len > 0 && n + 1 + len < TXT) {
            name[n++] = '.';
            memcpy(name + n, v, (size_t)len);
            n += len;
        }
    }
    name[n] = 0;
    return symtab_find_or_create(name, SK_VAR);
}

static int sym_get_int(Sym *s);
static int expr_eval(Sym *s, char *out);

/* sym_GetText: text of a symbol into out (TXT bytes). Returns the index of the resolved symbol for
   kind 2, minus the length for the '?' random literal, else 0. */
static int sym_text(Sym *s, char *out) {
    out[0] = 0;
    if (!s) return 0;
    if (s->ref == -1 && s->alias != 0) return sym_text(sym_get(s->alias), out);
    switch (s->kind) {
    case SK_VAR:
        snprintf(out, TXT, "%s", s->type == ST_NONE ? (s->name ? s->name : "") : (s->str ? s->str : ""));
        return 0;
    case SK_LITERAL:
        if (s->name[0] == '?') { snprintf(out, TXT, "%d", rand() % 10); return -(int)strlen(out); }
        if (s->name[0] == '"' || s->name[0] == '\'') {
            size_t l = strlen(s->name);
            snprintf(out, TXT, "%s", s->name + 1);
            if (l >= 2 && (out[l - 2] == '"' || out[l - 2] == '\'')) out[l - 2] = 0;
        } else snprintf(out, TXT, "%s", s->name);
        return 0;
    case SK_INDEXED: {
        int idx = resolve_indexed(s);
        sym_text(sym_get(idx), out);
        return idx;
    }
    case SK_PIPE: {
        char src[TXT];
        int slen, start, cnt;
        if (s->nops < 1) return 0;
        sym_text(sym_get(s->ops[0]), src);
        slen = (int)strlen(src);
        if (s->f0 == 1) {
            start = s->nops > 1 ? sym_get_int(sym_get(s->ops[1])) : 1;
            if (slen < start) { out[0] = 0; return 0; }
            start = start < 2 ? 0 : start - 1;
            snprintf(out, TXT, "%s", src + start);
            return 0;
        }
        cnt = s->nops > 2 ? sym_get_int(sym_get(s->ops[2])) : 0;
        if (cnt < 0) cnt = 0;
        if (slen < cnt) cnt = slen;
        if (s->nops < 2 || s->ops[1] == -1) { snprintf(out, TXT, "%s", src + (slen - cnt)); return cnt; }
        start = sym_get_int(sym_get(s->ops[1]));
        if (slen < start) { out[0] = 0; return 0; }
        start = start < 2 ? 0 : start - 1;
        if (slen < start + cnt) cnt = slen - start;
        memcpy(out, src + start, (size_t)cnt);
        out[cnt] = 0;
        return 0;
    }
    case SK_EXPR:
        if (expr_eval(s, out) != 0) snprintf(out, TXT, "%s", s->name);
        return 0;
    }
    return 0;
}

/* sym_ResolveAndGetText */
static void sym_rtext(Sym *s, char *out) {
    int i;
    if (!s) { out[0] = 0; return; }
    if (s->ref == -1 && s->alias != 0) { sym_rtext(sym_get(s->alias), out); return; }
    i = sym_text(s, out);
    if (i > 0) sym_text(sym_get(i), out);
}

/* resolve indexed to the target symbol */
static Sym *sym_resolve(Sym *s, char *tmp) {
    int i;
    if (!s) return NULL;
    i = sym_text(s, tmp);
    return i > 0 ? sym_get(i) : s;
}

static int sym_get_int(Sym *s) {
    char t[TXT];
    if (!s) return 0;
    if (s->ref == -1 && s->alias != 0) return sym_get_int(sym_get(s->alias));
    if (s->kind < 2) {
        if (s->type == ST_INT) return s->ival;
        if (s->type == ST_FLOAT) {
            double f = floor(s->dval), c = ceil(s->dval);
            return (int)((c - s->dval >= s->dval - f) ? f : c);
        }
        if (s->kind == SK_VAR && s->str && s->str[0] == '+') return atoi(s->str + 1); /* procedure "+pc" */
        return 0;
    }
    sym_text(s, t);
    return atoi(t);
}

static double sym_get_number(Sym *s) {
    char t[TXT];
    double d = 0;
    if (!s) return 0;
    if (s->ref == -1 && s->alias != 0) return sym_get_number(sym_get(s->alias));
    if (s->kind < 2) {
        if (s->type == ST_INT) return s->ival;
        if (s->type == ST_FLOAT) return s->dval;
        return 0;
    }
    sym_text(s, t);
    sscanf(t, "%lf", &d);
    return d;
}

/* sym_ResolveValueRecursive: the object a symbol refers to */
static Obj *sym_object(Sym *s) {
    if (!s) return NULL;
    if (s->ref == -1 && s->alias != 0) return sym_object(sym_get(s->alias));
    if (s->kind == SK_VAR) {
        if (s->type == ST_OBJECT && s->obj && !s->obj->dead) return s->obj;
        return NULL;
    }
    if (s->kind == SK_INDEXED) return sym_object(sym_get(resolve_indexed(s)));
    return NULL;
}

/* mps_ResolveObjectSymbol */
static Obj *sym_resolve_object(Sym *s) {
    char t[TXT];
    int i = sym_text(s, t);
    return sym_object(i > 0 ? sym_get(i) : s);
}

/* sym_Assign: copy src's value into dst */
static void sym_copy(Sym *dst, Sym *src) {
    char t[TXT];
    int i;
    if (dst == src) return;
    i = sym_text(src, t);
    if (i > 0) src = sym_get(i);
    if (src->type == ST_OBJECT) {
        Obj *o = sym_object(src);
        if (dst->ref == 0 && src->ref == 0) {
            /* owner to owner: Clone (only animations clone; everything else gives nothing) */
            sym_set_object(dst, NULL);
            LOGT("object copy of %s gives no object\n", src->name);
            (void)o;
        } else if (dst->ref == -1) {
            dst->alias = symtab_index_of(src->name);
        } else {
            sym_set_object(dst, o);
            dst->ref = 1;
        }
    } else {
        if (i > 0) sym_text(src, t);
        sym_assign_value(dst, t, -1);
    }
}

/* ---------- expressions ---------- */

static const char *g_pf;   /* postfix cursor */
static int g_opcount;
static int g_experr;

static void tmp_init(Sym *t) {
    memset(t, 0, sizeof *t);
    t->f0 = -1;
    t->ref = 1;
    t->kind = SK_VAR;
    t->type = ST_STRING;
}
static void tmp_free(Sym *t) { free(t->str); t->str = NULL; }

static void apply_op(Sym *res, char op, Sym *right, Sym *left) {
    int numeric;
    double l = 0, r = 0;
    char lt[TXT], rt[TXT];
    if (g_experr) return;
    if (left->type == ST_OBJECT && right->type == ST_OBJECT) { sym_set_int(res, 0); return; }
    numeric = left->type >= ST_INT && right->type >= ST_INT;
    if (!numeric && strchr("-*/\\%^", op)) { g_experr = 7; return; }
    if (numeric) { l = sym_get_number(left); r = sym_get_number(right); }
    sym_text(left, lt);
    sym_text(right, rt);
    switch (op) {
    case '/':
        if (r * r >= 1e-20) sym_set_double(res, l / r); else g_experr = 5;
        break;
    case '!': sym_set_int(res, 0); break;
    case '#':
        if (!numeric) sym_set_int(res, strlen(lt) == strlen(rt) ? strcmp(lt, rt) != 0 : 1);
        else sym_set_int(res, l != r);
        break;
    case '$': {
        /* evaluate a string as an expression: not used by the shipped scripts */
        LOGI("expr: '$' operator not implemented (%s)\n", rt);
        sym_assign_value(res, rt, -1);
        break;
    }
    case '%': {
        int d = (int)r;
        if (d == 0) g_experr = 4; else sym_set_int(res, (int)l % d);
        break;
    }
    case '*': sym_set_double(res, l * r); break;
    case '+':
        if (!numeric) {
            char cat[TXT];
            if (strlen(lt) + strlen(rt) < 0x80) {
                snprintf(cat, sizeof cat, "%s%s", lt, rt);
                sym_assign_value(res, cat, -1);
            } else g_experr = 2;
        } else sym_set_double(res, l + r);
        break;
    case '-': sym_set_double(res, l - r); break;
    case '@': {
        const char *f = strstr(rt, lt);
        sym_set_int(res, f ? (int)(f - rt) + 1 : 0);
        break;
    }
    case '<':
        if (!numeric) sym_set_int(res, strcmp(lt, rt) < 0); else sym_set_int(res, l < r);
        break;
    case '=':
        if (!numeric) sym_set_int(res, strlen(lt) == strlen(rt) ? strcmp(lt, rt) == 0 : 0);
        else sym_set_int(res, l == r);
        break;
    case '>':
        if (!numeric) sym_set_int(res, strcmp(lt, rt) > 0); else sym_set_int(res, l > r);
        break;
    case '\\': {
        int d = (int)r;
        if (d == 0) g_experr = 4; else sym_set_int(res, (int)l / d);
        break;
    }
    case '^': {
        double p = 1;
        int k, n = (int)r;
        if (l < 0 && (double)n != r) { g_experr = 5; break; }
        if ((double)n == r && n >= 0) { for (k = 0; k < n; k++) p *= l; }
        else { /* fractional or negative powers: not used by the game scripts */
            p = 1; for (k = 0; k < (n < 0 ? -n : n); k++) p *= l; if (n < 0 && p != 0) p = 1 / p;
        }
        sym_set_double(res, p);
        break;
    }
    case '~':
        if (right->type != ST_NONE) sym_set_int(res, right->f0);
        else sym_set_int(res, (int)strlen(rt));
        break;
    default:
        g_experr = 1;
    }
}

static void eval_operand(Sym *e, Sym *out) {
    const char *c = g_pf;
    if (*c == 'z') { sym_set_int(out, 0); g_pf++; return; }
    g_pf++;
    if (*c == 't') {
        g_opcount--;
        if (g_opcount >= 0 && g_opcount < e->nops) sym_copy(out, sym_get(e->ops[g_opcount]));
        return;
    }
    {
        char op = *g_pf;
        Sym a, b;
        g_pf = c + 2;
        tmp_init(&a);
        eval_operand(e, &a);
        if (strchr("~$", op)) {
            apply_op(out, op, &a, &a);
        } else {
            tmp_init(&b);
            eval_operand(e, &b);
            apply_op(out, op, &a, &b);
            tmp_free(&b);
        }
        tmp_free(&a);
    }
}

static int expr_eval(Sym *s, char *out) {
    Sym r;
    const char *save_pf = g_pf;
    int save_cnt = g_opcount, save_err = g_experr, err;
    g_experr = 0;
    g_pf = s->str ? s->str : "";
    g_opcount = s->f0;
    tmp_init(&r);
    eval_operand(s, &r);
    if (!g_experr) sym_text(&r, out);
    err = g_experr;
    tmp_free(&r);
    g_pf = save_pf;
    g_opcount = save_cnt;
    g_experr = save_err;
    return err;
}

/* ---------- loading ---------- */

static int rd_u32(FILE *f, int be, u32 *v) {
    u8 b[4];
    if (fread(b, 1, 4, f) != 4) return 0;
    *v = be ? rd32be(b) : rd32le(b);
    return 1;
}
static int rd_u16(FILE *f, int be, u16 *v) {
    u8 b[2];
    if (fread(b, 1, 2, f) != 2) return 0;
    *v = be ? rd16be(b) : rd16le(b);
    return 1;
}
static char *rd_str(FILE *f, int be) {
    u32 n;
    char *s;
    if (!rd_u32(f, be, &n) || n == 0xFFFFFFFFu) return NULL;
    if (n > 1 << 20) return NULL;
    s = xmalloc(n + 1);
    if (fread(s, 1, n, f) != n) { free(s); return NULL; }
    s[n] = 0;
    return s;
}

static void free_code(Script *s) {
    free(s->code); s->code = NULL; s->ncode = 0;
    free(s->words); s->words = NULL; s->nwords = 0;
}

void mps_init(void) {
    memset(&g_script, 0, sizeof g_script);
    symtab_builtins();
}

int mps_load(const char *name) {
    Script *s = &g_script;
    FILE *f;
    u8 order;
    int be, i;
    u32 n;
    LOGI("=== script %s ===\n", name);
    /* reset */
    free_code(s);
    symtab_clear();
    g_evq_n = 0;
    obj_collect();
    memset(s, 0, sizeof *s);
    snprintf(s->name, sizeof s->name, "%s", name);
    s->forsp = -1;
    s->resumed = 1;
    s->cond = 1;
    f = open_data_file("scripts", name);
    if (!f) f = open_data_file("INSTALL", name);
    if (!f) { LOGE("script %s not found\n", name); return 0; }
    if (fread(&order, 1, 1, f) != 1 || (order != 1 && order != 2)) {
        LOGE("script %s: source scripts are not supported yet (byte 0 = %d)\n", name, order);
        fclose(f);
        return 0;
    }
    be = order == 1;
    rd_u32(f, be, &n);
    s->ncode = (int)n;
    s->code = xcalloc(n + 1, sizeof(Instr));
    for (i = 0; i < (int)n; i++) {
        u8 op; u16 a;
        if (fread(&op, 1, 1, f) != 1 || !rd_u16(f, be, &a)) break;
        s->code[i].op = op;
        s->code[i].arg = (s16)a;
    }
    rd_u32(f, be, &n);
    s->nwords = (int)n;
    s->words = xcalloc(n + 4, sizeof(s16));
    for (i = 0; i < (int)n; i++) { u16 w = 0; rd_u16(f, be, &w); s->words[i] = (s16)w; }
    s->words[n] = s->words[n + 1] = s->words[n + 2] = -1;
    rd_u32(f, be, &n);
    for (i = 3; i < (int)n; i++) {
        Sym *y = sym_new();
        u32 v;
        y->ref = 1;
        rd_u32(f, be, &v); y->kind = (int)v;
        rd_u32(f, be, &v); y->type = (int)v;
        if (y->type == ST_OBJECT) y->type = ST_NONE;
        if (y->type == ST_INT) { rd_u32(f, be, &v); y->ival = (int)v; }
        else if (y->type == ST_FLOAT) {
            u16 l = 0; char buf[256];
            rd_u16(f, be, &l);
            if (l > 255) l = 255;
            if (fread(buf, 1, l, f) != l) l = 0;
            buf[l] = 0;
            y->dval = atof(buf);
        }
        rd_u32(f, be, &v); y->arrmax = (int)v;
        rd_u32(f, be, &v); y->alias = (int)v;
        rd_u32(f, be, &v); y->f0 = (int)v;
        rd_u32(f, be, &v); y->ref = (int)v;
        y->name = rd_str(f, be);
        if (!y->name) y->name = xstrdup("");
        y->str = rd_str(f, be);
        if (!rd_u32(f, be, &v)) v = 0xFFFFFFFFu;
        if (v != 0xFFFFFFFFu && v < 4096) {
            u32 k;
            y->nops = (int)v;
            y->ops = xcalloc(v ? v : 1, sizeof(s16));
            for (k = 0; k < v; k++) { u16 w = 0; rd_u16(f, be, &w); y->ops[k] = (s16)w; }
        }
        symtab_add(y);
    }
    fclose(f);
    s->loaded = 1;
    s->running = 1;
    s->status = 1;
    LOGI("script %s: %d instructions, %d words, %d symbols\n", name, s->ncode, s->nwords, g_nsyms);
    return 1;
}

/* ---------- interpreter ---------- */

#define W(i) (s->words[(i)])

static Obj *g_receiver_obj;

static void return_from_event(Script *s) {
    s->sp = s->saved_sp;
    s->cond = s->saved_cond;
    s->pc = s->saved_pc;
    s->waiting = s->saved_waiting;
    s->in_event = 0;
}

static void enter_event(Script *s, int pc) {
    s->in_event = 1;
    s->saved_sp = s->sp;
    s->saved_cond = s->cond;
    s->saved_pc = s->pc;
    s->saved_waiting = s->waiting;
    s->waiting = 0;
    s->pc = pc;
}

static void push_ret(Script *s, int v) {
    if (s->sp < (int)(sizeof s->stack / sizeof s->stack[0]) - 1) s->stack[s->sp++] = (s16)v;
    else LOGE("script stack overflow\n");
}

static void request_switch_name(const char *n) {
    snprintf(g_pending, sizeof g_pending, "%s", n);
    g_pending_switch = 1;
}

void mps_request_switch(const char *name) { request_switch_name(name); g_script.running = 0; }
int mps_switch_pending(void) { return g_pending_switch != 0; }

/* 'drop' keywords (mps_ExecKeyword); returns 1 when the word was a keyword */
static int exec_keyword(Script *s, int *w) {
    char t[TXT];
    Sym *k = sym_get(W(*w));
    const char *n = k && k->name ? k->name : "";
    if (!strcmp(n, "schedule")) { s->sched_pc = 0; s->in_event = 0; return 1; }
    if (!strcmp(n, "idle")) { s->idle_pc = 0; s->in_event = 0; return 1; }
    if (!strcmp(n, "stack")) { s->saved_sp = 0; s->sp = 0; return 1; }
    if (!strcmp(n, "wait")) { s->saved_waiting = 0; s->waiting = 0; return 1; }
    if (!strcmp(n, "[")) {
        /* drop [ name : reset every "name.member" symbol */
        int i, base, len;
        char prefix[TXT];
        (*w)++;
        base = sym_text(sym_get(W(*w)), t);
        if (base < 1) base = W(*w);
        snprintf(prefix, sizeof prefix, "%s.", sym_get(base) ? sym_get(base)->name : "");
        len = (int)strlen(prefix);
        for (i = 0; i < g_nsyms; i++)
            if (!strncmp(g_syms[i]->name, prefix, (size_t)len) && g_syms[i]->name[len] && !strchr(g_syms[i]->name + len, '.'))
                sym_assign_value(g_syms[i], NULL, -2);
        return 1;
    }
    if (!strcmp(n, "trinkets")) {
        int i;
        for (i = 0; i < g_nsyms; i++)
            if (g_syms[i]->type == ST_OBJECT && g_syms[i]->ref == 0) sym_assign_value(g_syms[i], NULL, -2);
        return 1;
    }
    if (!strcmp(n, "var")) {
        int i;
        (*w)++;
        sym_text(sym_get(W(*w)), t);
        i = symtab_index_of(t);
        if (i != -1) sym_assign_value(sym_get(i), NULL, -2);
        return 1;
    }
    if (!strcmp(n, "script")) {
        (*w)++;
        sym_text(sym_get(W(*w)), t);
        if (!strcmp(t, "stack")) { while (g_scene_sp > 0) free(g_scene_stack[--g_scene_sp]); }
        return 1;
    }
    return 0;
}

void mps_forget_object(Obj *o) {
    int i;
    for (i = 0; i < g_nsyms; i++) {
        Sym *y = g_syms[i];
        if (y->type == ST_OBJECT && y->obj == o) { y->obj = NULL; sym_assign_value(y, NULL, -3); }
    }
}

static const char *say_join(Script *s, int w, char *buf, int bufsz) {
    int n = 0;
    buf[0] = 0;
    while (W(w) != -1) {
        char t[TXT];
        int l;
        sym_text(sym_get(W(w)), t);
        w++;
        l = (int)strlen(t);
        if (n + l < bufsz - 1) {
            memcpy(buf + n, t, (size_t)l);
            buf[n + l] = ' ';
            n += l + 1;
        }
    }
    if (n) n--;
    buf[n] = 0;
    return buf;
}

static void append_debug_txt(const char *line) {
    char p[600];
    FILE *f;
    snprintf(p, sizeof p, "debug.txt");
    f = fopen(p, "a");
    if (f) { fprintf(f, "%s\n", line); fclose(f); }
}

static void exec_one(Script *s) {
    Instr in;
    int w;
    char t[TXT];

    if (!s->running || s->blocked || !s->code) { s->status = ST_STOPPED; return; }
    if (g_pause_until && plat_ticks_ms() > g_pause_until) { g_pause_until = 0; s->waiting = 0; }
    if (s->waiting) return;
    if (s->pc < 0 || s->pc > s->ncode) { s->status = ST_STOPPED; return; }
    in = s->code[s->pc++];
    w = (u16)in.arg;
    switch (in.op) {
    case 0x06: { /* call */
        int idx = W(w), prev = -1;
        t[0] = 0;
        while (idx != -1 && prev != idx) {
            int cur = idx;
            sym_rtext(sym_get(idx), t);
            idx = symtab_index_of(t);
            prev = cur;
        }
        if (t[0] == '+') {
            push_ret(s, s->pc);
            s->pc = atoi(t + 1);
            s->event_calls += s->in_event;
        } else {
            /* calling a script: push the current one on the scene stack and switch */
            if (g_scene_sp < 32) g_scene_stack[g_scene_sp++] = xstrdup(s->name);
            request_switch_name(t);
            s->running = 0;
        }
        break;
    }
    case 0x07: /* procedure */
        if (s->sp == 0) {
            while (s->pc < s->ncode && s->code[s->pc++].op != 0x0F) {}
            break;
        } else {
            int callpc = s->stack[s->sp - 1] - 1;
            int a = (callpc >= 0 && callpc < s->ncode) ? (u16)s->code[callpc].arg + 1 : 0;
            if (!a) break;
            while (W(a) != -1 && (w++, W(w) != -1)) {
                Sym *src = sym_get(W(a));
                Sym *dst = sym_get(W(w));
                a++;
                if (src && dst) {
                    /* parameters are passed as text (sym_GetValuePtr + sym_AssignValue) */
                    char v[TXT];
                    sym_text(src, v);
                    sym_assign_value(dst, v, -1);
                }
            }
        }
        break;
    case 0x08: { /* for init */
        ForFrame *f;
        if (W(w) == -1) return;
        if (W(w + 1) != -1) {
            if (s->forsp < 63) s->forsp++;
            f = &s->fors[s->forsp];
            f->cur = (s16)sym_get_int(sym_resolve(sym_get(W(w + 1)), t));
            if (W(w + 2) == -1) { f->end = 0; f->step = -1; }
            else {
                f->end = (s16)sym_get_int(sym_resolve(sym_get(W(w + 2)), t));
                if (W(w + 3) == -1) f->step = 1;
                else f->step = (s16)sym_get_int(sym_resolve(sym_get(W(w + 3)), t));
            }
            f->exitpc = (s->pc + 1 <= s->ncode) ? s->code[s->pc + 1].arg : 0;
            f->dir = f->cur < f->end ? 1 : -1;
            f->cur = (s16)(f->cur - f->step);
        }
        break;
    }
    case 0x09: /* for condition */
        if (W(w) != -1 && W(w + 1) != -1 && s->forsp >= 0) {
            ForFrame *f = &s->fors[s->forsp];
            f->cur = (s16)(f->cur + f->step);
            sym_set_int(sym_resolve(sym_get(W(w)), t), f->cur);
            if (f->dir == 0) s->cond = 0;
            else if (f->cur == f->end) { s->cond = 1; f->dir = 0; }
            else s->cond = f->dir >= 1 ? f->cur < f->end : f->end < f->cur;
            break;
        }
        /* fall through: while-loop form */
    case 0x0C: /* if */
        if (W(w) == -1) s->cond = 1;
        else { sym_rtext(sym_get(W(w)), t); s->cond = t[0] != '0'; }
        break;
    case 0x0A: /* branch if false */
        if (s->cond) break;
        /* fall through */
    case 0x0B: /* jump */
        s->pc = (s16)in.arg;
        if (s->forsp != -1 && s->fors[s->forsp].exitpc == s->pc) s->forsp--;
        break;
    case 0x0D: case 0x1D:
        break;
    case 0x0E: { /* say */
        char buf[256];
        say_join(s, w, buf, sizeof buf);
        LOGI("say: %s\n", buf);
        append_debug_txt(buf);
        break;
    }
    case 0x0F: /* end of procedure */
        if (!s->in_event || s->event_calls != 0) {
            if (s->sp == 0) { s->pc--; s->status = ST_STOPPED; break; }
            s->pc = s->stack[--s->sp];
            if (s->in_event) s->event_calls--;
        } else {
            return_from_event(s);
            s->status = ST_YIELD;
        }
        break;
    case 0x12: { /* assignment / object creation */
        Sym *dst = sym_resolve(sym_get(W(w)), t), *src;
        if (!dst) break;
        w++;
        src = sym_get(W(w));
        if (!src) { sym_assign_value(dst, NULL, -2); break; }
        if (src->kind == SK_VAR && src->type == ST_NONE) {
            obj_factory_fn fac;
            sym_text(src, t);
            fac = class_find(t);
            if (fac) {
                const char *argv[32];
                char argbuf[32][256];
                Msg m;
                int argc = 0;
                Obj *o;
                while (W(w + 1) != -1 && argc < 32) {
                    w++;
                    sym_text(sym_get(W(w)), argbuf[argc]);
                    argv[argc] = argbuf[argc];
                    argc++;
                }
                m.argc = argc; m.argv = argv; m.pos = 0;
                o = fac(&m);
                if (!o) { LOGI("%s: constructor gave no object\n", t); sym_set_int(dst, 0); }
                else { sym_set_object(dst, o); g_receiver_obj = o; }
                break;
            }
        }
        if (src->type == ST_OBJECT) sym_copy(dst, src);
        else if (dst != src) {
            sym_text(src, t);
            sym_assign_value(dst, t, -1);
        }
        break;
    }
    case 0x13: /* drop */
        for (; W(w) != -1; w++) {
            Sym *y;
            if (exec_keyword(s, &w)) continue;
            y = sym_resolve(sym_get(W(w)), t);
            if (!y) continue;
            if (y->type == ST_OBJECT) {
                /* symtab_ReplaceObjectRefs: clear every variable that refers to the object; it is
                   destroyed only if one of them owns it */
                Obj *o = sym_object(y);
                if (o) {
                    int i, owned = 0;
                    for (i = 0; i < g_nsyms; i++)
                        if (g_syms[i]->type == ST_OBJECT && g_syms[i]->obj == o && g_syms[i]->ref == 0) owned = 1;
                    mps_forget_object(o);
                    if (owned) obj_drop(o);
                } else sym_assign_value(y, NULL, -2);
            } else sym_assign_value(y, NULL, -2);
        }
        break;
    case 0x15: { /* bare command */
        cmd_fn fn;
        const char *argv[32];
        char argbuf[32][256];
        Msg m;
        int argc = 0;
        sym_text(sym_get(W(w)), t);
        fn = cmd_find(t);
        while (W(w + 1) != -1 && argc < 32) {
            w++;
            sym_rtext(sym_get(W(w)), argbuf[argc]);
            argv[argc] = argbuf[argc];
            argc++;
        }
        m.argc = argc; m.argv = argv; m.pos = 0;
        if (fn) fn(&m);
        else LOGI("command %s not implemented\n", t);
        break;
    }
    case 0x16: /* wait */
        s->waiting = 1;
        break;
    case 0x17: case 0x18: { /* idle / schedule <slices> <proc> */
        double v = sym_get_number(sym_resolve(sym_get(W(w)), t));
        if (v != 0) {
            int pc = sym_get_int(sym_get(W(w + 1))) + 1;
            if (in.op == 0x17) { s->idle_pc = pc; s->idle_limit = (int)v; s->idle_count = 0; }
            else { s->sched_pc = pc; s->sched_limit = (int)v; s->sched_count = 0; }
        }
        break;
    }
    case 0x1A: s->resumed = 0; break;
    case 0x1B: s->resumed = 1; break;
    case 0x1C: { /* pause <ms> */
        double v = sym_get_number(sym_resolve(sym_get(W(w)), t));
        if (v != 0) { g_pause_until = plat_ticks_ms() + (u32)v; s->waiting = 1; }
        break;
    }
    case 0x23: { /* set obj prop [args] value */
        Sym *os = sym_resolve(sym_get(W(w)), t);
        Obj *o = sym_object(os);
        char prop[TXT];
        if (!o) { LOGT("set on non-object %s\n", os ? os->name : "?"); break; }
        w++;
        sym_text(sym_get(W(w)), prop);
        if (W(w + 1) == -1) { obj_unbind_event(o, prop); break; }
        {
            const char *argv[32];
            char argbuf[32][256];
            Msg m;
            int argc = 0;
            Sym *vs;
            char val[TXT];
            while (w++, W(w + 1) != -1) {
                if (argc < 32) { sym_text(sym_get(W(w)), argbuf[argc]); argv[argc] = argbuf[argc]; argc++; }
            }
            vs = sym_resolve(sym_get(W(w)), t);
            if (vs && vs->kind == SK_VAR && vs->str && vs->str[0] == '+') {
                obj_bind_event(o, prop, sym_get_int(vs) + 1);
            } else {
                sym_text(vs, val);
                m.argc = argc; m.argv = argv; m.pos = 0;
                if (!obj_set(o, prop, &m, val)) LOGI("set %s.%s = %s: not handled\n", o->cls->name, prop, val);
            }
        }
        break;
    }
    case 0x24: { /* get obj prop [args] var */
        int objw = W(w);
        Sym *os = sym_resolve(sym_get(objw), t);
        Obj *o;
        char prop[TXT], out[TXT];
        const char *argv[32];
        char argbuf[32][256];
        Msg m;
        int argc = 0, have = 0;
        Sym *dst;
        w++;
        sym_text(sym_get(W(w)), prop);
        while (w++, W(w + 1) != -1) {
            if (argc < 32) { sym_text(sym_get(W(w)), argbuf[argc]); argv[argc] = argbuf[argc]; argc++; }
        }
        dst = sym_resolve(sym_get(W(w)), t);
        o = sym_object(os);
        out[0] = 0;
        if (!strcmp(prop, "name")) {
            if (objw == 1) { const char *n = o ? mps_object_var_name(o) : NULL; if (n) { snprintf(out, sizeof out, "%s", n); have = 1; } }
            else if (os) { snprintf(out, sizeof out, "%s", os->name); have = 1; }
        } else if (o) {
            m.argc = argc; m.argv = argv; m.pos = 0;
            have = obj_get(o, prop, &m, out, sizeof out);
            if (!have) LOGI("get %s.%s: not handled\n", o->cls->name, prop);
        }
        if (have && dst) sym_assign_value(dst, out, -1);
        break;
    }
    case 0x25: /* yield on/off: the engine runs a slice per frame either way */
        break;
    case 0x28: { /* play obj method args */
        Obj *o = sym_resolve_object(sym_get(W(w)));
        char method[TXT];
        const char *argv[32];
        char argbuf[32][256];
        Msg m;
        int argc = 0;
        w++;
        if (!o) { LOGT("play on non-object\n"); break; }
        method[0] = 0;
        if (W(w) != -1) {
            sym_text(sym_get(W(w)), method);
            while (w++, W(w) != -1) {
                if (argc < 32) { sym_text(sym_get(W(w)), argbuf[argc]); argv[argc] = argbuf[argc]; argc++; }
            }
        }
        m.argc = argc; m.argv = argv; m.pos = 0;
        if (!obj_play(o, method[0] ? method : "default", &m))
            LOGI("play %s.%s: not handled\n", o->cls->name, method[0] ? method : "default");
        break;
    }
    case 0x2E: /* quit */
        g_quit_requested = 1;
        /* fall through */
    case 0x2D: /* relay "next.mps" */
        sym_rtext(sym_get(W(w)), t);
        if (in.op == 0x2D) request_switch_name(t);
        s->running = 0;
        break;
    case 0x19: /* exit: back to the previous script on the scene stack */
        s->running = 0;
        g_pending_switch = 2;
        break;
    default:
        s->pc--;
        s->status = ST_STOPPED;
        break;
    }
}

static void run_pending_events(void);

void mps_run_slice(int budget) {
    Script *s = &g_script;
    if (!s->loaded) return;
    g_exec_depth++;
    s->status = 1;
    while (budget-- > 0) {
        exec_one(s);
        if (g_pending_switch || s->status == ST_STOPPED || s->status == ST_YIELD) break;
        if (g_evq_n) { g_exec_depth--; run_pending_events(); g_exec_depth++; }
    }
    g_exec_depth--;
    run_pending_events();
}

static void run_event_now(int pc, Obj *recv, const char *tag) {
    Script *s = &g_script;
    int saved, guard = 200000;
    if (!s->loaded || !s->running || s->blocked) return;
    if (!s->resumed) return;
    if (tag && tag[0]) sym_assign_value(sym_get(1), tag, -1);
    else sym_set_object(sym_get(1), recv);
    s->event_calls = 0;
    if (s->in_event) return_from_event(s);
    enter_event(s, pc);
    saved = s->status;
    s->status = 1;
    g_exec_depth++;
    do {
        exec_one(s);
    } while (s->status != 0 && !g_pending_switch && s->status != ST_YIELD && s->status != ST_STOPPED && --guard > 0);
    g_exec_depth--;
    if (guard <= 0) LOGE("event procedure at %d did not return\n", pc);
    s->status = saved;
}

static void run_pending_events(void) {
    while (g_evq_n > 0 && g_exec_depth == 0 && !g_pending_switch) {
        PendingEvent e = g_evq[0];
        memmove(g_evq, g_evq + 1, (size_t)(g_evq_n - 1) * sizeof *g_evq);
        g_evq_n--;
        if (e.recv && e.recv->dead) continue;
        run_event_now(e.pc, e.recv, e.tag);
    }
}

void mps_run_event(int pc, Obj *receiver, const char *tag) {
    if (g_exec_depth > 0) {
        if (g_evq_n < 64) {
            PendingEvent *e = &g_evq[g_evq_n++];
            e->pc = pc; e->recv = receiver;
            snprintf(e->tag, sizeof e->tag, "%s", tag ? tag : "");
        }
        return;
    }
    run_event_now(pc, receiver, tag);
    run_pending_events();
}

void mps_tick_timers(u32 now) {
    static u32 last;
    Script *s = &g_script;
    if (!s->loaded) return;
    if (last == 0) last = now;
    while (now - last >= 100) {
        last += 100;
        s->sched_count++;
        s->idle_count++;
        if (s->sched_pc && s->sched_count > s->sched_limit) {
            int pc = s->sched_pc;
            s->sched_pc = 0; s->sched_count = 0; s->idle_count = 0;
            mps_run_event(pc, NULL, "schedule");
        }
        if (s->idle_pc && s->idle_count > s->idle_limit) {
            s->idle_count = 0;
            mps_run_event(s->idle_pc, NULL, "idle");
        }
    }
}

void mps_do_pending_switch(void) {
    char name[256];
    int kind = g_pending_switch;
    if (!kind) return;
    g_pending_switch = 0;
    if (kind == 2) {
        if (g_scene_sp == 0) { LOGI("exit with an empty scene stack\n"); return; }
        snprintf(name, sizeof name, "%s", g_scene_stack[g_scene_sp - 1]);
        free(g_scene_stack[--g_scene_sp]);
    } else snprintf(name, sizeof name, "%s", g_pending);
    mps_load(name);
}

void mps_set_result_int(int v) { sym_set_int(sym_get(2), v); }
void mps_set_result_str(const char *v) { sym_assign_value(sym_get(2), v, -1); }

Obj *mps_lookup_object(const char *varname) {
    int i = symtab_index_of(varname);
    return i < 0 ? NULL : sym_resolve_object(sym_get(i));
}

/* symtab_LookupByName with the mark flag: the variable becomes a reference, so dropping it no longer
   destroys the object (the caller takes ownership) */
Obj *mps_take_object(const char *varname) {
    int i = symtab_index_of(varname);
    Sym *s;
    Obj *o;
    if (i < 0) return NULL;
    s = sym_get(i);
    o = sym_resolve_object(s);
    if (o) {
        char t[TXT];
        Sym *r = sym_resolve(s, t);
        while (r && r->ref == -1 && r->alias) r = sym_get(r->alias);
        if (r) r->ref = 1;
    }
    return o;
}

const char *mps_object_var_name(Obj *o) {
    int i;
    for (i = 3; i < g_nsyms; i++)
        if (g_syms[i]->type == ST_OBJECT && g_syms[i]->obj == o && g_syms[i]->ref == 0) return g_syms[i]->name;
    for (i = 3; i < g_nsyms; i++)
        if (g_syms[i]->type == ST_OBJECT && g_syms[i]->obj == o) return g_syms[i]->name;
    return NULL;
}

void mps_debug_dump_symbols(void) {
    int i;
    for (i = 0; i < g_nsyms; i++) {
        Sym *y = g_syms[i];
        LOGI("sym %4d k%d t%d ref%d f0=%d name=[%s] str=[%s]\n", i, y->kind, y->type, y->ref, y->f0, y->name, y->str ? y->str : "(null)");
    }
}
