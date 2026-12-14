/* Headless platform for testing: a virtual clock, input from a script file, frames written as PNG.
   Input script lines (times in ms of virtual time):
     <t> down <x> <y> | up <x> <y> | move <x> <y> | click <x> <y> | key <name-or-char> (ctrl-<char> for Ctrl)
     <t> shot <file.png>       write the current frame
     <t> quit
   Args: --data <disc root> --out <dir> --input <file> [--until <ms>] [--every <ms>] [--log <n>] */
#include "platform.h"
#include "png.h"
#include <dirent.h>
#include <ctype.h>
#include <signal.h>
#include <unistd.h>
#include <execinfo.h>

typedef struct { u32 t; int type; int x, y, key; char arg[256]; } ScriptLine;

static u32 g_now;
static int g_jitter;
static u32 g_until = 60000, g_every;
static char g_out[512] = "frames";
static ScriptLine *g_lines;
static int g_nlines, g_pos;
static int g_quit;
static u8 g_frame[SCREEN_W * SCREEN_H], g_pal[768];
static int g_have_frame;
static u32 g_next_every;
static plat_audio_fn g_audio;
static FILE *g_logf;

enum { L_EVENT = 1, L_SHOT, L_QUIT };

static int parse_key(const char *s) {
    if (!strcmp(s, "space")) return KEY_SPACE;
    if (!strcmp(s, "return")) return KEY_RETURN;
    if (!strcmp(s, "esc")) return KEY_ESCAPE;
    if (!strcmp(s, "backspace")) return KEY_BACKSPACE;
    if (!strcmp(s, "delete")) return KEY_DELETE;
    if (!strcmp(s, "enter")) return KEY_ENTER;
    return (unsigned char)s[0];
}

static void load_script(const char *path) {
    FILE *f = fopen(path, "r");
    char line[512];
    int cap = 0;
    if (!f) { fprintf(stderr, "cannot open input %s\n", path); return; }
    while (fgets(line, sizeof line, f)) {
        ScriptLine l;
        char cmd[32] = "", a[256] = "";
        int x = 0, y = 0;
        unsigned t;
        memset(&l, 0, sizeof l);
        if (line[0] == '#' || sscanf(line, "%u %31s", &t, cmd) < 2) continue;
        l.t = t;
        if (!strcmp(cmd, "down") || !strcmp(cmd, "up") || !strcmp(cmd, "move") || !strcmp(cmd, "click")) {
            sscanf(line, "%*u %*s %d %d", &x, &y);
            l.x = x; l.y = y; l.type = L_EVENT;
            l.key = !strcmp(cmd, "down") ? EV_MOUSEDOWN : !strcmp(cmd, "up") ? EV_MOUSEUP : !strcmp(cmd, "move") ? EV_MOUSEMOVE : -1;
            if (l.key == -1) {
                ScriptLine d = l, u = l;
                d.key = EV_MOUSEDOWN; u.key = EV_MOUSEUP; u.t = l.t + 80;
                if (g_nlines + 2 > cap) { cap = cap * 2 + 16; g_lines = xrealloc(g_lines, (size_t)cap * sizeof *g_lines); }
                g_lines[g_nlines++] = d;
                g_lines[g_nlines++] = u;
                continue;
            }
        } else if (!strcmp(cmd, "key")) {
            sscanf(line, "%*u %*s %255s", a);
            l.type = L_EVENT; l.key = EV_KEYDOWN;
            if (!strncmp(a, "ctrl-", 5) && a[5]) { l.y = 2; l.x = parse_key(a + 5); }   /* l.y = mods */
            else l.x = parse_key(a);
        } else if (!strcmp(cmd, "shot")) {
            sscanf(line, "%*u %*s %255s", a);
            l.type = L_SHOT; snprintf(l.arg, sizeof l.arg, "%s", a);
        } else if (!strcmp(cmd, "quit")) {
            l.type = L_QUIT;
        } else continue;
        if (g_nlines + 1 > cap) { cap = cap * 2 + 16; g_lines = xrealloc(g_lines, (size_t)cap * sizeof *g_lines); }
        g_lines[g_nlines++] = l;
    }
    fclose(f);
}

/* --watchdog <s>: after s seconds of real time, print where the engine is (a hang in C code) and stop */
static void watchdog(int sig) {
    void *bt[32];
    int n = backtrace(bt, 32);
    (void)sig;
    if (g_logf) fflush(g_logf);
    fprintf(stderr, "watchdog: still running at virtual time %u ms\n", (unsigned)g_now);
    backtrace_symbols_fd(bt, n, 2);
    _exit(3);
}

int plat_init(int argc, char **argv) {
    int i;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--data") && i + 1 < argc) snprintf(g_data_root, sizeof g_data_root, "%s", argv[++i]);
        else if (!strcmp(argv[i], "--out") && i + 1 < argc) snprintf(g_out, sizeof g_out, "%s", argv[++i]);
        else if (!strcmp(argv[i], "--input") && i + 1 < argc) load_script(argv[++i]);
        else if (!strcmp(argv[i], "--until") && i + 1 < argc) g_until = (u32)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--every") && i + 1 < argc) g_every = (u32)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--log") && i + 1 < argc) g_log_level = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--jitter")) g_jitter = 1;
        else if (!strcmp(argv[i], "--watchdog") && i + 1 < argc) { signal(SIGALRM, watchdog); alarm((unsigned)atoi(argv[++i])); }
    }
    {
        char p[600];
        snprintf(p, sizeof p, "%s/engine.log", g_out);
        g_logf = fopen(p, "w");
    }
    return 0;
}

void plat_shutdown(void) { if (g_logf) fclose(g_logf); }

void plat_vlog(int level, const char *fmt, va_list ap) {
    va_list ap2;
    va_copy(ap2, ap);
    fprintf(stderr, "[%6u] ", g_now);
    vfprintf(stderr, fmt, ap);
    if (g_logf) { fprintf(g_logf, "[%6u] ", g_now); vfprintf(g_logf, fmt, ap2); fflush(g_logf); }
    va_end(ap2);
    (void)level;
}

int plat_find_file_ci(const char *subdir, const char *name, char *out, size_t outsz) {
    char dir[600];
    DIR *d;
    struct dirent *e;
    snprintf(dir, sizeof dir, "%s/%s", g_data_root, subdir);
    d = opendir(dir);
    if (!d) {
        /* the subdirectory itself may differ in case */
        DIR *r = opendir(g_data_root);
        if (!r) return 0;
        while ((e = readdir(r))) if (str_ieq(e->d_name, subdir)) { snprintf(dir, sizeof dir, "%s/%s", g_data_root, e->d_name); break; }
        closedir(r);
        d = opendir(dir);
        if (!d) return 0;
    }
    while ((e = readdir(d))) {
        if (str_ieq(e->d_name, name)) {
            snprintf(out, outsz, "%s/%s", dir, e->d_name);
            closedir(d);
            return 1;
        }
    }
    closedir(d);
    return 0;
}

int plat_list_dir(const char *subdir, void (*fn)(const char *name, void *ctx), void *ctx) {
    char dir[600];
    DIR *d, *r;
    struct dirent *e;
    int n = 0;
    snprintf(dir, sizeof dir, "%s/%s", g_data_root, subdir);
    d = opendir(dir);
    if (!d && (r = opendir(g_data_root))) {
        while ((e = readdir(r))) if (str_ieq(e->d_name, subdir)) { snprintf(dir, sizeof dir, "%s/%s", g_data_root, e->d_name); break; }
        closedir(r);
        d = opendir(dir);
    }
    if (!d) return 0;
    while ((e = readdir(d))) { if (e->d_name[0] != '.') { fn(e->d_name, ctx); n++; } }
    closedir(d);
    return n;
}

/* --jitter: every clock read moves time on by 1 ms, as a real clock would within a frame */
u32 plat_ticks_ms(void) { if (g_jitter) g_now++; return g_now; }
const char *plat_save_path(void) { return "4THADV.DAT"; }

static void save_shot(const char *name) {
    char p[800];
    if (!g_have_frame) return;
    snprintf(p, sizeof p, "%s/%s", g_out, name);
    png_write_indexed(p, g_frame, SCREEN_W, SCREEN_H, g_pal);
    LOGI("shot %s\n", p);
}

void plat_sleep_ms(int ms) {
    s16 buf[2048];
    u32 before = g_now;
    if (ms < 1) ms = 1;
    g_now += (u32)ms;
    if (g_audio) {
        /* drain audio at the real rate so sound timing matches */
        int frames = (int)((u64)(g_now) * 22050 / 1000 - (u64)before * 22050 / 1000);
        while (frames > 0) { int n = frames > 2048 ? 2048 : frames; g_audio(buf, n); frames -= n; }
    }
    if (g_now >= g_until) g_quit = 1;
}

int plat_poll_event(PlatEvent *e) {
    while (g_pos < g_nlines && g_lines[g_pos].t <= g_now) {
        ScriptLine *l = &g_lines[g_pos++];
        if (l->type == L_SHOT) { save_shot(l->arg); continue; }
        if (l->type == L_QUIT) { g_quit = 1; continue; }
        memset(e, 0, sizeof *e);
        e->type = l->key;
        if (l->key == EV_KEYDOWN) { e->key = l->x; e->mods = l->y; } else { e->x = l->x; e->y = l->y; }
        return 1;
    }
    return 0;
}

void plat_present(const u8 *pixels, const u8 *palette) {
    memcpy(g_frame, pixels, sizeof g_frame);
    memcpy(g_pal, palette, sizeof g_pal);
    g_have_frame = 1;
    if (g_every && g_now >= g_next_every) {
        char n[64];
        snprintf(n, sizeof n, "f%06u.png", g_now);
        save_shot(n);
        g_next_every = g_now + g_every;
    }
}

void plat_audio_start(plat_audio_fn fn) { g_audio = fn; }
void plat_audio_lock(void) {}
void plat_audio_unlock(void) {}
int plat_should_quit(void) { return g_quit; }
void plat_text_input(int wanted) { (void)wanted; }
int g_headless_osk_opens;   /* counts plat_text_open calls, for the test log */
void plat_text_open(void) { g_headless_osk_opens++; LOGI("osk: open\n"); }
void plat_cursor_drawn(int drawn) { (void)drawn; }
