/* RWorldPort: players, the 0xBE8-byte player record, named properties and 4THADV.DAT.
   Offsets follow the Player object of 4THADV32.EXE (player_get_* 00450c63.., play_newGame 00451930,
   play_distributeItems 004509b2, play_autoLevel 004506a9, worldport_InitPlayerRecord 004517d3). */
#include "obj.h"
#include "mps.h"
#include "platform.h"

typedef struct Prop { char key[96]; char val[128]; struct Prop *next; } Prop;

static Prop *prop_find(Prop *l, const char *k) {
    for (; l; l = l->next) if (!strcmp(l->key, k)) return l;
    return NULL;
}
static void prop_set(Prop **l, const char *k, const char *v) {
    Prop *p = prop_find(*l, k);
    if (!p) {
        Prop **pp;
        p = xcalloc(1, sizeof *p);
        snprintf(p->key, sizeof p->key, "%s", k);
        for (pp = l; *pp; pp = &(*pp)->next) {}   /* keep insertion order for the save file */
        *pp = p;
    }
    snprintf(p->val, sizeof p->val, "%s", v);
}

#define PREC_SIZE 0xBE8
typedef struct Player { char name[32]; u8 rec[PREC_SIZE]; Prop *props; struct Player *next; } Player;

static Prop *g_globals, *g_defaults;
static Player *g_players, *g_cur;
static int g_in_game;
static int g_autolvl[64][4];   /* wsAutoLeveling A, B, X, Y per location (004f6618 + loc*0x10) */

static const struct { int id; const char *name; } g_locations[] = {
    {1,"CWS1"},{2,"CWS2"},{3,"CWS3"},{4,"CWS4"},{5,"OWS1"},{6,"OWS2"},{7,"OWS3"},{8,"OWS4"},{9,"PWS1"},{10,"PWS2"},
    {12,"CBA1"},{13,"CBA2"},{15,"CHUB"},{16,"OHUB"},{18,"CMA"},{19,"OMA"},{21,"CLOC01"},{22,"CLOC02"},{23,"CLOC03"},
    {24,"CLOC04"},{25,"CLOC05"},{26,"CLOC06"},{27,"CLOC07"},{28,"CLOC08a"},{29,"CLOC08b"},{30,"CLOC09"},{31,"CLOC11"},
    {32,"CLOC13"},{33,"CLOC14"},{34,"OLOC02"},{35,"OLOC03"},{36,"OLOC04"},{37,"OLOC05"},{38,"OLOC06"},{39,"OLOC07"},
    {40,"OLOC08"},{41,"OLOC09"},{42,"PBA"},{43,"PLOC2"},{44,"PLOC3"},{46,"SIGNIN"},{0,""}
};
const char *location_name(int id) {
    int i;
    for (i = 0; g_locations[i].id && g_locations[i].id != id; i++) {}
    return g_locations[i].name;
}
int location_id(const char *name) {
    int i;
    for (i = 0; g_locations[i].id && strcmp(g_locations[i].name, name) != 0; i++) {}
    return g_locations[i].id;
}

/* ---------- record access ---------- */

static Player g_none;   /* stands in when no player is active */
#define P (g_cur ? g_cur : &g_none)

static s32 R(int off) { return (off >= 0 && off + 4 <= PREC_SIZE) ? (s32)rd32le(P->rec + off) : 0; }
static void Wr(int off, s32 v) {
    u8 *b;
    if (off < 0 || off + 4 > PREC_SIZE) return;
    b = P->rec + off;
    b[0] = (u8)v; b[1] = (u8)(v >> 8); b[2] = (u8)(v >> 16); b[3] = (u8)(v >> 24);
}
/* the decompiled code indexes two int arrays: wsCG(k) = +0x1EC + 4k, wsG(k) = +0x1FC + 4k */
#define CG(k) (0x1EC + 4 * (k))
#define GG(k) (0x1FC + 4 * (k))

static int cur_loc(void) { return R(0xBE4); }
static int loc_arg(const char *s) { return s[0] ? location_id(s) : cur_loc(); }

/* the 12 backpack slots (+0xB64), for RBackPack */
int player_backpack_item(int slot) { return (slot >= 0 && slot < 12) ? R(0xb64 + slot * 4) : 0; }
void player_backpack_set(int slot, int id) { if (slot >= 0 && slot < 12) Wr(0xb64 + slot * 4, id); }

static int rnd(void) { return rand() & 0x7FFF; }
static int random_index_except(int n, int except) {
    int r;
    if (n < 1) return 0;
    r = rnd() % n;
    if (r == except) r = (r + 1) % n;
    return r;
}
static void shuffle(int *a, int n) {
    int k;
    if (n < 2) return;
    for (k = 0; k < n * 2; k++) {
        int i = random_index_except(n, -1), j = random_index_except(n, i), t = a[i];
        a[i] = a[j]; a[j] = t;
    }
}

static const int tbl_pattern[5] = { 4, 4, 4, 3, 4 };   /* 004d07d8 */
static const int tbl_items[5] = { 39, 39, 39, 39, 44 };  /* 004d07ec */

static void distribute_items(void) {
    int loc = cur_loc(), items[12], i, k;
    struct { int id; double ratio; int count; } e[4], t;
    if (loc != 15 && loc != 16) return;
    if (loc == 15) {
        for (i = 0; i < 4; i++) e[i].id = i + 1;
        for (i = 0; i < 12; i++) items[i] = rnd() % 12 + 1;
    } else {
        int r94 = R(0x94);
        for (i = 0; i < 4; i++) e[i].id = i + 5;
        for (i = 0; i < 12; i++) {
            int m = tbl_pattern[r94 >= 0 && r94 < 5 ? r94 : 0];
            items[i] = R(0xB94 + r94 * 0x10 + ((R(0xCC + r94 * 48 + i * 4) - 1) % m) * 4);
        }
    }
    for (i = 0; i < 4; i++) {
        int id = e[i].id;
        if (R(CG(id * 0x3a - 6)) < 1) e[i].ratio = 1.0;
        else e[i].ratio = (double)R(CG(id * 0x3a - 0xb)) / (double)R(CG(id * 0x3a - 6));
    }
    for (k = 2; k >= 0; k--)
        for (i = k; i < 3; i++)
            if (e[i + 1].ratio < e[i].ratio) { t = e[i]; e[i] = e[i + 1]; e[i + 1] = t; }
    if (e[3].ratio - e[0].ratio < 0.251) { e[0].count = 3; e[1].count = 3; e[2].count = 3; e[3].count = 3; }
    else if (e[3].ratio - e[0].ratio < 0.5) {
        if (e[2].ratio - e[1].ratio >= 0.1) { e[0].count = 4; e[1].count = 4; e[2].count = 2; e[3].count = 2; }
        else { e[0].count = 4; e[1].count = 3; e[2].count = 3; e[3].count = 2; }
    } else {
        if (e[1].ratio - e[0].ratio >= 0.5) { e[0].count = 6; e[1].count = 2; e[2].count = 2; e[3].count = 2; }
        else { e[0].count = 5; e[1].count = 3; e[2].count = 2; e[3].count = 2; }
    }
    k = 0;
    for (i = 0; i < 4; i++) {
        int id = e[i].id, j;
        Wr(CG(id * 0x3a - 0xb), 0);
        Wr(CG(id * 0x3a - 6), 0);
        for (j = 0; j < 6; j++) Wr(0x224 + id * 0xe8 + j * 4, 0);
        for (j = 0; j < e[i].count && k < 12; j++) Wr(0x224 + id * 0xe8 + j * 4, items[k++]);
    }
}

static int bad_pair(const int *a) {
    return (a[0] == 0 && a[1] == 3) || (a[0] == 1 && a[1] == 2) || (a[0] == 2 && a[1] == 1) || (a[0] == 3 && a[1] == 0);
}

static void new_game(void) {
    int i, j, a[4], b[4];
    for (i = 0; i < 2; i++) Wr(CG(i * 0xb - 0x74), 0);
    for (i = 0; i < 2; i++) {
        Wr(CG(i * 0xe - 100), 0);
        for (j = 0; j < 12; j++) Wr(CG(i * 0xe + j - 99), 0);
        Wr(CG(i * 0xe - 0x57), 0);
    }
    for (i = 0; i < 2; i++) Wr(CG(i * 0xb - 6), 0);
    for (i = 0; i < 10; i++) {
        Wr(0x234 + i * 0xe8 + 0xc4, 0);
        for (j = 0; j < 20; j++) Wr(0x234 + j * 4 + i * 0xe8 + 0x24, 0);
        for (j = 0; j < 4; j++) Wr(0x234 + j * 4 + i * 0xe8 + 0x90, 0);
        for (j = 0; j < 6; j++) { Wr(0x234 + j * 4 + i * 0xe8 + 0xd8, 0); Wr(0x234 + j * 4 + i * 0xe8 + 0xf0, 0); }
    }
    for (i = 0; i < 12; i++) Wr(0xB64 + i * 4, 0);
    for (i = 0; i < 4; i++) { a[i] = i; b[i] = i; }
    shuffle(a, 4); shuffle(b, 4);
    for (i = 0; i < tbl_pattern[0]; i++) Wr(0xB94 + i * 4, a[0] * 4 + b[i] + 13);
    shuffle(a, 4); shuffle(b, 4);
    for (i = 0; i < tbl_pattern[1]; i++) Wr(0xB94 + 0x10 + i * 4, a[i] * 4 + b[i] + 13);
    shuffle(b, 4);
    do shuffle(a, 4); while (bad_pair(a));
    if (random_index_except(1, 2) == 1) {
        Wr(0xBB4, a[0] * 4 + b[0] + 13); Wr(0xBB8, a[1] * 4 + b[0] + 13);
        Wr(0xBBC, a[0] * 4 + b[1] + 13); Wr(0xBC0, a[1] * 4 + b[1] + 13);
    } else {
        Wr(0xBB4, a[0] * 4 + b[0] + 13); Wr(0xBB8, a[0] * 4 + b[1] + 13);
        Wr(0xBBC, a[1] * 4 + b[0] + 13); Wr(0xBC0, a[1] * 4 + b[1] + 13);
    }
    shuffle(b, 4);
    do shuffle(a, 4); while (bad_pair(a));
    Wr(0xBC4, a[0] * 4 + b[0] + 13); Wr(0xBC8, a[0] * 4 + b[1] + 13); Wr(0xBCC, a[1] * 4 + b[2] + 13);
    shuffle(a, 4); shuffle(b, 4);
    Wr(0xBD4, a[0] * 4 + b[0] + 13); Wr(0xBD8, a[1] * 4 + b[1] + 13);
    Wr(0xBDC, a[0] * 4 + b[0] + 13); Wr(0xBE0, a[2] * 4 + b[2] + 13);
    /* per round: a shuffled 1..n sequence of 12 with mixed parity and an uneven step pattern */
    for (i = 0; i < 5; i++) {
        int seq[44], n = tbl_items[i], k = 12, odd = 0, even = 0, irregular = 0, step0 = 0;
        for (k = 0; k < n; k++) seq[k] = k + 1;
        k = 12;
        do {
            if (k == 12) {
                int d;
                shuffle(seq, n);
                irregular = 0; even = 0; odd = 0; k = 0;
                d = (seq[1] - seq[0]) % tbl_pattern[i];
                step0 = d < 0 ? -d : d;
            }
            if (!odd && (seq[k] & 1)) odd = 1;
            else even = 1;
            if (k > 1 && !irregular) {
                int d = (seq[k] - seq[k - 1]) % tbl_pattern[i];
                if ((d < 0 ? -d : d) != step0) irregular = 1;
            }
            k++;
        } while (!odd || !even || !irregular);
        for (k = 0; k < 12; k++) Wr(0xCC + i * 48 + k * 4, seq[k]);
    }
    Wr(0xBE4, 15); distribute_items();
    Wr(0xBE4, 16); distribute_items();
    Wr(0xBE4, 12);
}

static void init_record(void) {
    int i, j;
    for (i = 0; i < 2; i++) {
        for (j = 0; j < 4; j++) { Wr(i * 0x2c + 8 + j * 4, 0); Wr(i * 0x2c + 0x20 + j * 4, 0); }
        Wr(4 + i * 0x2c, 1);
        Wr(0x18 + i * 0x2c, 1);
    }
    for (i = 0; i < 2; i++) {
        for (j = 0; j < 4; j++) { Wr(i * 0x2c + 0x1c0 + j * 4, 0); Wr(i * 0x2c + 0x1d8 + j * 4, 0); }
        Wr(0x1bc + i * 0x2c, 1);
        Wr(0x1d0 + i * 0x2c, 1);
    }
    for (i = 0; i < 10; i++) {
        int b = i * 0xe8;
        Wr(0x2a8 + b, 0);
        for (j = 0; j < 4; j++) { Wr(b + 0x2ac + j * 4, 0); Wr(b + 0x2fc + j * 4, 0); }
        Wr(0x254 + b, 1); Wr(700 + b, 0); Wr(0x2c0 + b, 1); Wr(0x2d4 + b, 0);
        for (j = 0; j < 20; j++) Wr(b + 600 + j * 4, 0);
        for (j = 0; j < 4; j++) { Wr(b + 0x2d8 + j * 4, 0); Wr(b + 0x2e8 + j * 4, 0); }
    }
    for (i = 0; i < 12; i++) Wr(0xb64 + i * 4, 0);
    new_game();
}

static Player *player_new(const char *name) {
    Player *p = xcalloc(1, sizeof *p), **pp, *save = g_cur;
    Prop *d;
    snprintf(p->name, sizeof p->name, "%s", name);
    g_cur = p;
    init_record();
    g_cur = save;
    for (d = g_defaults; d; d = d->next) prop_set(&p->props, d->key, d->val);
    prop_set(&p->props, "playerName", name);
    for (pp = &g_players; *pp; pp = &(*pp)->next) {}
    *pp = p;
    return p;
}

static int player_count(void) { int n = 0; Player *p; for (p = g_players; p; p = p->next) n++; return n; }

/* ---------- 4THADV.DAT ---------- */

static const struct { int off, len; } g_sections[] = {
    {0x0CC, 60 * 4}, {0xB64, 12 * 4}, {0xB94, 20 * 4}, {0xBE4, 4}, {0x004, 2 * 0x2C}, {0x05C, 2 * 0x38}, {0x1BC, 2 * 0x2C}, {0x254, 10 * 0xE8}
};

static char *read_line(FILE *f, char *buf, int sz) {
    int n;
    if (!fgets(buf, sz, f)) return NULL;
    n = (int)strlen(buf);
    while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) buf[--n] = 0;
    return buf;
}

static char g_save_path[512] = "4THADV.DAT";

void save_load(const char *path) {
    FILE *f;
    char k[256], v[256];
    snprintf(g_save_path, sizeof g_save_path, "%s", path);
    f = fopen(path, "rb");
    if (!f) { LOGI("no save file %s\n", path); return; }
    while (read_line(f, k, sizeof k) && strcmp(k, "GLOBAL_END") != 0) {
        if (!read_line(f, v, sizeof v)) break;
        prop_set(&g_globals, k, v);
    }
    for (;;) {
        Player *p = xcalloc(1, sizeof *p), **pp;
        size_t i;
        int ok = 1;
        Prop *n;
        for (i = 0; i < sizeof g_sections / sizeof g_sections[0]; i++)
            if (fread(p->rec + g_sections[i].off, 1, (size_t)g_sections[i].len, f) != (size_t)g_sections[i].len) { ok = 0; break; }
        if (!ok) { free(p); break; }
        while (read_line(f, k, sizeof k) && strcmp(k, "PLAYER_END") != 0) {
            if (!read_line(f, v, sizeof v)) break;
            prop_set(&p->props, k, v);
        }
        n = prop_find(p->props, "playerName");
        snprintf(p->name, sizeof p->name, "%s", n ? n->val : "?");
        for (pp = &g_players; *pp; pp = &(*pp)->next) {}
        *pp = p;
    }
    fclose(f);
    LOGI("save file: %d players\n", player_count());
}

void save_write(void) {
    FILE *f = fopen(g_save_path, "wb");
    Prop *q;
    Player *p;
    if (!f) { LOGE("cannot write %s\n", g_save_path); return; }
    for (q = g_globals; q; q = q->next) fprintf(f, "%s\n%s\n", q->key, q->val);
    fprintf(f, "GLOBAL_END\n");
    for (p = g_players; p; p = p->next) {
        size_t i;
        for (i = 0; i < sizeof g_sections / sizeof g_sections[0]; i++)
            fwrite(p->rec + g_sections[i].off, 1, (size_t)g_sections[i].len, f);
        for (q = p->props; q; q = q->next)
            if (strcmp(q->key, "inGame") != 0) fprintf(f, "%s\n%s\n", q->key, q->val);
        fprintf(f, "PLAYER_END\n");
    }
    fclose(f);
}

/* ---------- record properties ---------- */

static int rec_get_prop(const char *prop, Msg *m, char *out, int outsz) {
    const char *a1, *a2;
    int loc, sub, i, v;
#define OUTI(x) do { out_int(out, outsz, (x)); return 1; } while (0)
#define OUT0() do { out_str(out, outsz, "0"); return 1; } while (0)
    if (!strcmp(prop, "currentDataset")) {
        a1 = msg_next(m); a2 = msg_next(m);
        loc = loc_arg(a1); sub = a2[0] ? atoi(a2) : -1;
        if (sub != -1 && (sub < 1 || sub > 4)) OUT0();
        if (loc >= 12 && loc <= 13) { if (sub == -1) sub = R(loc * 0x2c - 0x1f8); OUTI(R(loc * 0x2c - 0x20c + sub * 4)); }
        if (loc >= 0x12 && loc <= 0x14) { if (sub == -1) sub = R(loc * 0x2c - 0x148); OUTI(R(loc * 0x2c - 0x15c + sub * 4)); }
        if (loc >= 1 && loc <= 11) { if (sub == -1) sub = R(0x1d8 + loc * 0xe8); OUTI(R(loc * 0xe8 + 0x1c0 + sub * 4)); }
        OUT0();
    }
    if (!strcmp(prop, "currentLevel")) {
        loc = loc_arg(msg_next(m));
        if (loc >= 12 && loc <= 13) OUTI(R(loc * 0x2c - 0x1f8));
        if (loc >= 0x12 && loc <= 0x13) OUTI(R(loc * 0x2c - 0x148));
        if (loc >= 1 && loc <= 10) OUTI(R(0x1d8 + loc * 0xe8));
        OUT0();
    }
    if (!strcmp(prop, "hubRoundsCompleted")) {
        loc = loc_arg(msg_next(m));
        if (loc >= 15 && loc <= 16) OUTI(R(loc * 0x38 - 0x2ec));
        OUT0();
    }
    if (!strcmp(prop, "isAutoLevelingEnabled")) {
        loc = loc_arg(msg_next(m));
        if (loc >= 12 && loc <= 13) OUTI(R(loc * 0x2c - 0x20c));
        if (loc >= 0x12 && loc <= 0x13) OUTI(R(loc * 0x2c - 0x15c));
        if (loc >= 1 && loc <= 10) OUTI(R(0x16c + loc * 0xe8));
        OUT0();
    }
    if (!strcmp(prop, "itemPresent")) {
        i = atoi(msg_next(m)) - 1;
        loc = loc_arg(msg_next(m));
        if (loc >= 15 && loc <= 16 && i >= 0 && i <= 11) OUTI(R(loc * 0x38 - 0x2e8 + i * 4));
        if (loc >= 1 && loc <= 10 && i >= 0 && i <= 5) OUTI(R(loc * 0xe8 + 0x23c + i * 4));
        OUT0();
    }
    if (!strcmp(prop, "itemsPresentCount")) {
        loc = loc_arg(msg_next(m)); v = 0;
        if (loc >= 15 && loc <= 16) { for (i = 0; i < 12; i++) if (R(loc * 0x38 - 0x2e8 + i * 4)) v++; OUTI(v); }
        if (loc >= 1 && loc <= 10) { for (i = 0; i < 6; i++) if (R(loc * 0xe8 + 0x23c + i * 4)) v++; OUTI(v); }
        OUT0();
    }
    if (!strcmp(prop, "levelColor")) {
        i = atoi(msg_next(m)) - 1;
        loc = loc_arg(msg_next(m));
        if (loc >= 12 && loc <= 13) OUTI(R(loc * 0x2c - 0x1f0 + i * 4));
        if (loc >= 0x12 && loc <= 0x13) OUTI(R(loc * 0x2c - 0x140 + i * 4));
        if (loc >= 1 && loc <= 10) OUTI(R(loc * 0xe8 + 0x214 + i * 4));
        OUT0();
    }
    if (!strcmp(prop, "missingItemSlot")) {
        i = atoi(msg_next(m)) - 1;
        if (i < 0 || i > 11) OUT0();
        OUTI(R(R(0x94) * 0x30 + 0xcc + i * 4));
    }
    if (!strcmp(prop, "patternItem")) {
        int r = R(0x94);
        i = atoi(msg_next(m)) - 1;
        if (i < 0 || r < 0 || r > 4 || i >= tbl_pattern[r]) OUT0();
        OUTI(R(r * 0x10 + 0xb94 + i * 4));
    }
    if (!strcmp(prop, "patternItemCount")) { int r = R(0x94); OUTI(r >= 0 && r < 5 ? tbl_pattern[r] : 0); }
    if (!strcmp(prop, "visitedCount")) {
        loc = loc_arg(msg_next(m));
        if (loc >= 12 && loc <= 13) OUTI(R(loc * 0x2c - 500));
        if (loc >= 15 && loc <= 16) OUTI(R(loc * 0x38 - 0x2b8));
        if (loc >= 0x12 && loc <= 0x13) OUTI(R(loc * 0x2c - 0x144));
        if (loc >= 1 && loc <= 10) OUTI(R(0x210 + loc * 0xe8));
        OUT0();
    }
    if (!strcmp(prop, "wsCurrentLevelEntryCount")) {
        loc = loc_arg(msg_next(m));
        if (loc >= 1 && loc <= 10) OUTI(R(loc * 0xe8 + 0x1d8 + R(0x1d8 + loc * 0xe8) * 4));
        OUT0();
    }
    if (!strcmp(prop, "wsNextItemInQueue")) {
        loc = loc_arg(msg_next(m));
        if (loc >= 1 && loc <= 10) OUTI(R(0x224 + loc * 0xe8));
        OUT0();
    }
    if (!strcmp(prop, "wsTotalCorrectGuessCount") || !strcmp(prop, "wsTotalGuessCount")) {
        int base = prop[7] == 'C' ? 0x1ec : 0x1fc;
        a1 = msg_next(m); a2 = msg_next(m);
        loc = loc_arg(a1);
        if (loc < 1 || loc > 10) OUT0();
        sub = a2[0] ? atoi(a2) : R(0x1d8 + loc * 0xe8);
        if (sub < 1 || sub > 4) OUT0();
        OUTI(R(loc * 0xe8 + base + sub * 4));
    }
    if (!strcmp(prop, "backpackItemPresent")) {
        i = atoi(msg_next(m));
        if (i < 0 || i > 11) OUT0();
        OUTI(R(0xb64 + i * 4));
    }
    return 0;
#undef OUTI
#undef OUT0
}

static int rec_set_prop(const char *prop, Msg *m, const char *value) {
    const char *a1, *a2;
    int loc, sub, v = atoi(value), i;
    if (!strcmp(prop, "currentDataset")) {
        a1 = msg_next(m); a2 = msg_next(m);
        loc = loc_arg(a1); sub = a2[0] ? atoi(a2) : -1;
        if (sub != -1 && (sub < 1 || sub > 4)) return 1;
        if (loc >= 12 && loc <= 13) { if (sub == -1) sub = R(loc * 0x2c - 0x1f8); Wr(loc * 0x2c - 0x20c + sub * 4, v); }
        else if (loc >= 0x12 && loc <= 0x14) { if (sub == -1) sub = R(loc * 0x2c - 0x148); Wr(loc * 0x2c - 0x15c + sub * 4, v); }
        else if (loc >= 1 && loc <= 11) { if (sub == -1) sub = R(0x1d8 + loc * 0xe8); Wr(loc * 0xe8 + 0x1c0 + sub * 4, v); }
        return 1;
    }
    if (!strcmp(prop, "currentLevel")) {
        loc = loc_arg(msg_next(m));
        if (loc >= 12 && loc <= 13) Wr(loc * 0x2c - 0x1f8, (s8)v);
        else if (loc >= 0x12 && loc <= 0x13) Wr(loc * 0x2c - 0x148, (s8)v);
        else if (loc >= 1 && loc <= 10) {
            if ((s8)v != R(0x1d8 + loc * 0xe8)) {
                for (i = 0; i < 20; i++) Wr(loc * 0xe8 + 0x170 + i * 4, 0);
                Wr(0x1ec + loc * 0xe8, 0);
            }
            Wr(0x1d8 + loc * 0xe8, (s8)v);
        }
        return 1;
    }
    if (!strcmp(prop, "currentLocation")) { Wr(0xBE4, location_id(value)); return 1; }
    if (!strcmp(prop, "hubRoundsCompleted")) { loc = loc_arg(msg_next(m)); if (loc >= 15 && loc <= 16) Wr(loc * 0x38 - 0x2ec, (s8)v); return 1; }
    if (!strcmp(prop, "isAutoLevelingEnabled")) {
        loc = loc_arg(msg_next(m));
        if (loc >= 12 && loc <= 13) Wr(loc * 0x2c - 0x20c, v);
        else if (loc >= 0x12 && loc <= 0x13) Wr(loc * 0x2c - 0x15c, v);
        else if (loc >= 1 && loc <= 10) Wr(0x16c + loc * 0xe8, v);
        return 1;
    }
    if (!strcmp(prop, "visitedCount")) {
        loc = loc_arg(msg_next(m));
        if (loc >= 12 && loc <= 13) Wr(loc * 0x2c - 500, v);
        else if (loc >= 15 && loc <= 16) Wr(loc * 0x38 - 0x2b8, v);
        else if (loc >= 0x12 && loc <= 0x13) Wr(loc * 0x2c - 0x144, v);
        else if (loc >= 1 && loc <= 10) Wr(0x210 + loc * 0xe8, v);
        return 1;
    }
    if (!strcmp(prop, "wsCurrentLevelEntryCount")) {
        loc = loc_arg(msg_next(m));
        if (loc >= 1 && loc <= 10) Wr(loc * 0xe8 + 0x1d8 + R(0x1d8 + loc * 0xe8) * 4, v);
        return 1;
    }
    if (!strcmp(prop, "wsTotalCorrectGuessCount") || !strcmp(prop, "wsTotalGuessCount")) {
        int base = prop[7] == 'C' ? 0x1ec : 0x1fc;
        a1 = msg_next(m); a2 = msg_next(m);
        loc = loc_arg(a1);
        if (loc < 1 || loc > 10) return 1;
        sub = a2[0] ? atoi(a2) : R(0x1d8 + loc * 0xe8);
        if (sub >= 1 && sub <= 4) Wr(loc * 0xe8 + base + sub * 4, (s16)v);
        return 1;
    }
    return 0;
}

static void correct_guess(int loc, int correct) {
    int lvl;
    if (loc < 1 || loc > 10) return;
    lvl = R(CG(loc * 0x3a - 5));
    if (correct) Wr(CG(loc * 0x3a - 0xb), R(CG(loc * 0x3a - 0xb)) + 1);
    Wr(CG(loc * 0x3a - 6), R(CG(loc * 0x3a - 6)) + 1);
    if (correct) Wr(CG(loc * 0x3a + lvl), R(CG(loc * 0x3a + lvl)) + 1);
    Wr(GG(loc * 0x3a + lvl), R(GG(loc * 0x3a + lvl)) + 1);
    if (R(CG(loc * 0x3a)) == 20) {
        int k;
        for (k = 1; k < 20; k++) Wr(CG(loc * 0x3a + k - 0x20), R(CG(loc * 0x3a + k - 0x1f)));
        Wr(CG(loc * 0x3a - 0xb), correct);
    } else {
        int c = R(CG(loc * 0x3a));
        Wr(CG(loc * 0x3a), c + 1);
        Wr(CG(loc * 0x3a + c - 0x1f), correct);
    }
}

static void auto_level(int loc) {
    if (loc >= 12 && loc <= 13) {
        int lvl = R(CG(loc * 0xb - 0xf9));
        Wr(CG(loc * 0xb + lvl - 0xf8), 1);
        if (R(CG(loc * 0xb - 0xfe)) && lvl < 4) Wr(CG(loc * 0xb - 0xf9), lvl + 1);
    } else if (loc >= 0x12 && loc <= 0x13) {
        int lvl = R(CG(loc * 0xb - 0xcd));
        Wr(CG(loc * 0xb + lvl - 0xcc), 1);
        if (R(CG(loc * 0xb - 0xd2)) && lvl < 4) Wr(CG(loc * 0xb - 0xcd), lvl + 1);
    } else if (loc >= 1 && loc <= 10) {
        int A = g_autolvl[loc][0], B = g_autolvl[loc][1], X = g_autolvl[loc][2], Y = g_autolvl[loc][3];
        int n = 0, c = 0, it = 0, i1 = R(CG(loc * 0x3a)), i4, k;
        int hist0 = R(CG(loc * 0x3a - 0x20)), lvl = R(CG(loc * 0x3a - 5));
        for (; (i4 = i1 - 1) > -1 && n < B && it < Y; it++) {
            if (R(CG(loc * 0x3a + i1 - 0x20)) != 0) {
                n++;
                if (i4 < 1) c++;
                else if (R(CG(loc * 0x3a - 0x20 + i4)) != 0) c++;
            }
            i1 = i4;
        }
        if (B == n && A <= c) {
            Wr(GG(loc * 0x3a + lvl + 5), 1);
            if (hist0 && lvl < 4) Wr(CG(loc * 0x3a - 5), lvl + 1);
        } else if (it == Y && n < X) {
            Wr(GG(loc * 0x3a + lvl + 5), 2);
            if (hist0 && lvl > 1) Wr(CG(loc * 0x3a - 5), lvl - 1);
        } else return;
        for (k = 0; k < 20; k++) Wr(CG(loc * 0x3a + k - 0x1f), 0);
        Wr(CG(loc * 0x3a), 0);
    }
}

/* ---------- RWorldPort class ---------- */

int wp_play(Obj *o, const char *method, Msg *m) {
    int loc, id, i;
    (void)o;
    if (!strcmp(method, "addIntProperty") || !strcmp(method, "addStringProperty")) {
        const char *name = msg_next(m), *def = msg_next(m);
        if (!def[0]) def = "0";
        if (!prop_find(g_defaults, name)) prop_set(&g_defaults, name, def);
        if (g_cur && !prop_find(g_cur->props, name)) prop_set(&g_cur->props, name, def);
        return 1;
    }
    if (!strcmp(method, "addGlobalIntProperty") || !strcmp(method, "addGlobalStringProperty")) {
        const char *name = msg_next(m), *def = msg_next(m);
        if (!def[0]) def = "0";
        if (!prop_find(g_globals, name)) prop_set(&g_globals, name, def);
        return 1;
    }
    if (!strcmp(method, "activateDataFile")) return 1;
    if (!strcmp(method, "activatePlayer")) {
        const char *n = msg_next(m);
        Player *p;
        if (n[0] == '#') {
            i = atoi(n + 1);
            for (p = g_players; p && i > 0; p = p->next) i--;
        } else {
            for (p = g_players; p; p = p->next) if (str_ieq(p->name, n)) break;
            if (!p && n[0]) p = player_new(n);
        }
        if (p) g_cur = p;
        return 1;
    }
    if (!strcmp(method, "removePlayer")) {
        const char *n = msg_next(m);
        Player **pp;
        for (pp = &g_players; *pp; pp = &(*pp)->next)
            if (str_ieq((*pp)->name, n)) { Player *d = *pp; *pp = d->next; if (g_cur == d) g_cur = NULL; free(d); break; }
        return 1;
    }
    if (!strcmp(method, "newGame")) { new_game(); return 1; }
    if (!strcmp(method, "distributeItems")) { distribute_items(); return 1; }
    if (!strcmp(method, "addObject") || !strcmp(method, "removeObjectFromLocation")) {
        int add = method[0] == 'a';
        id = atoi(msg_next(m));
        loc = loc_arg(msg_next(m));
        if (id < 1 || id > 28) return 1;
        if (loc >= 15 && loc <= 16) {
            for (i = 0; i < 12 && R(loc * 0x38 - 0x2e8 + i * 4) != (add ? 0 : id); i++) {}
            if (i < 12) Wr(loc * 0x38 - 0x2e8 + i * 4, add ? id : 0);
        } else if (loc >= 1 && loc <= 10) {
            for (i = 0; i < 6 && R(0x23c + loc * 0xe8 + i * 4) != (add ? 0 : id); i++) {}
            if (i < 6) Wr(0x23c + loc * 0xe8 + i * 4, add ? id : 0);
        }
        return 1;
    }
    if (!strcmp(method, "backpackAddObject")) {
        id = atoi(msg_next(m));
        if (id < 1 || id > 28) return 1;
        for (i = 0; i < 12 && R(0xb64 + i * 4) != 0; i++) {}
        if (i < 12) Wr(0xb64 + i * 4, id);
        return 1;
    }
    if (!strcmp(method, "backpackRemoveObject")) {
        i = atoi(msg_next(m));
        if (i >= 0 && i < 12) Wr(0xb64 + i * 4, 0);
        return 1;
    }
    if (!strcmp(method, "removeNextObjectFromQueue")) {
        loc = loc_arg(msg_next(m));
        if (loc >= 1 && loc <= 10) {
            for (i = 0; i < 6; i++) Wr(0x224 + loc * 0xe8 + i * 4, R(0x228 + loc * 0xe8 + i * 4));
            Wr(0x238 + loc * 0xe8, 0);
        }
        return 1;
    }
    if (!strcmp(method, "correctGuess")) { correct_guess(loc_arg(msg_next(m)), 1); return 1; }
    if (!strcmp(method, "incorrectGuess")) { correct_guess(loc_arg(msg_next(m)), 0); return 1; }
    if (!strcmp(method, "autoLevel")) { auto_level(loc_arg(msg_next(m))); return 1; }
    LOGI("RWorldPort.%s: not implemented\n", method);
    return 1;
}

static int autolvl_index(const char *prop) {
    if (!strncmp(prop, "wsAutoLeveling", 14) && prop[14] && !prop[15]) {
        switch (prop[14]) { case 'A': return 0; case 'B': return 1; case 'X': return 2; case 'Y': return 3; }
    }
    return -1;
}

static void key_with_args(char *key, int keysz, const char *prop, Msg *m) {
    int n = snprintf(key, (size_t)keysz, "%s", prop);
    while (msg_remaining(m) > 0 && n < keysz - 1) n += snprintf(key + n, (size_t)(keysz - n), "|%s", msg_next(m));
}

int wp_get(Obj *o, const char *prop, Msg *m, char *out, int outsz) {
    char key[160];
    Prop *p;
    int k;
    (void)o;
    if (!strcmp(prop, "playersCount")) { out_int(out, outsz, player_count()); return 1; }
    if (!strcmp(prop, "playerName")) { out_str(out, outsz, g_cur ? g_cur->name : ""); return 1; }
    if (!strcmp(prop, "currentLocation")) { out_str(out, outsz, g_cur ? location_name(cur_loc()) : ""); return 1; }
    if (!strcmp(prop, "inGame")) { out_int(out, outsz, g_in_game); return 1; }
    if ((k = autolvl_index(prop)) >= 0) { int l = location_id(msg_next(m)); out_int(out, outsz, l > 0 && l < 64 ? g_autolvl[l][k] : 0); return 1; }
    if (g_cur && rec_get_prop(prop, m, out, outsz)) return 1;
    key_with_args(key, sizeof key, prop, m);
    if (g_cur && (p = prop_find(g_cur->props, key))) { out_str(out, outsz, p->val); return 1; }
    if ((p = prop_find(g_globals, key))) { out_str(out, outsz, p->val); return 1; }
    if ((p = prop_find(g_defaults, key))) { out_str(out, outsz, p->val); return 1; }
    out_str(out, outsz, "0");
    return 1;
}

int wp_set(Obj *o, const char *prop, Msg *m, const char *value) {
    char key[160];
    int k;
    (void)o;
    if (!strcmp(prop, "inGame")) { g_in_game = atoi(value); return 1; }
    if ((k = autolvl_index(prop)) >= 0) { int l = location_id(msg_next(m)); if (l > 0 && l < 64) g_autolvl[l][k] = atoi(value); return 1; }
    if (g_cur && rec_set_prop(prop, m, value)) return 1;
    key_with_args(key, sizeof key, prop, m);
    if (prop_find(g_globals, key)) { prop_set(&g_globals, key, value); return 1; }
    if (g_cur) prop_set(&g_cur->props, key, value);
    else prop_set(&g_defaults, key, value);
    return 1;
}

static const ObjClass class_RWorldPort = { "RWorldPort", NULL, NULL, wp_set, wp_get, wp_play };
static Obj *new_RWorldPort(Msg *m) { (void)m; return obj_new(&class_RWorldPort, sizeof(Obj)); }

/* --script testing: act as if the first saved player had signed in and started a game */
void player_debug_start(void) {
    if (!g_cur) g_cur = g_players;
    if (!g_cur) {
        /* --script with no save file: a fresh player (levels start at 1). Tests can queue an item
           (CF4_TEST_ITEM=1..28) in every worksheet, which a solved worksheet then hands out. */
        const char *ti = getenv("CF4_TEST_ITEM");
        g_cur = player_new("Test");
        if (g_cur && ti && atoi(ti) >= 1 && atoi(ti) <= 28) {
            int l;
            for (l = 1; l <= 10; l++) Wr(0x224 + l * 0xe8, atoi(ti));
        }
    }
    if (g_cur) {
        /* CF4_TEST_LEVEL=1..3: every activity at that level (headless tests; out/4THADV.DAT) */
        const char *tl = getenv("CF4_TEST_LEVEL");
        int l, v = tl ? atoi(tl) : 0;
        if (v >= 1 && v <= 3) {
            for (l = 1; l <= 10; l++) Wr(0x1d8 + l * 0xe8, v);
            for (l = 12; l <= 13; l++) Wr(l * 0x2c - 0x1f8, v);
            for (l = 0x12; l <= 0x13; l++) Wr(l * 0x2c - 0x148, v);
        }
        /* CF4_TEST_SET="prop=value;prop=value": RWorldPort properties, e.g. PLOC2VisitedCount=12 (the ending);
           inGame=0 runs the script in practice mode */
        g_in_game = 1;
        {
            const char *ts = getenv("CF4_TEST_SET");
            char buf[512], *tok, *save = NULL;
            snprintf(buf, sizeof buf, "%s", ts ? ts : "");
            for (tok = strtok_r(buf, ";", &save); tok; tok = strtok_r(NULL, ";", &save)) {
                char *eq = strchr(tok, '=');
                Msg none = { 0, NULL, 0 };
                if (!eq) continue;
                *eq = 0;
                wp_set(NULL, tok, &none, eq + 1);
            }
        }
    }
}

void player_register(void) {
    int l;
    for (l = 1; l <= 10; l++) { g_autolvl[l][0] = 5; g_autolvl[l][1] = 6; g_autolvl[l][2] = 4; g_autolvl[l][3] = 10; }
    save_load(plat_save_path());
    class_register("RWorldPort", new_RWorldPort);
}
