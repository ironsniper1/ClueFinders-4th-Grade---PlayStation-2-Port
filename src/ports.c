/* RScenePort (scene events, background music), RKbdInp (keyboard), movies are in movie.c. RWorldPort is in player.c. */
#include "trinket.h"
#include "sound.h"
#include "mps.h"
#include "platform.h"
#include <ctype.h>

int wp_play(Obj *o, const char *method, Msg *m);
int wp_get(Obj *o, const char *prop, Msg *m, char *out, int outsz);
int wp_set(Obj *o, const char *prop, Msg *m, const char *value);
void player_register(void);
void movie_register(void);

/* ======================= RScenePort ======================= */

typedef struct ScenePort { Obj obj; struct ScenePort *next; } ScenePort;
static ScenePort *g_scene_ports;
static int g_music_id, g_music_handle, g_music_volume = 100, g_music_paused, g_music_enabled = 1;

extern int g_movies_playing;   /* movie.c */

/* held: paused by a transition, or a movie (cutscene) is playing; the music waits */
static int music_held(void) { return g_music_paused || g_movies_playing > 0; }

static void music_stop(void) { if (g_music_handle) snd_stop(g_music_handle); g_music_handle = 0; }
static void music_start(void) {
    music_stop();
    if (g_music_id > 0 && g_music_enabled && !music_held()) {
        g_music_handle = snd_play(g_music_id, -1, g_music_volume, NULL, NULL);
        LOGI("music: start %d (handle %d)\n", g_music_id, g_music_handle);
    }
}

/* pause the playing music while held, resume or start it once nothing holds it */
static void music_update(void) {
    if (g_music_handle) snd_pause(g_music_handle, music_held());
    else if (!music_held()) music_start();
}

/* movie.c: a movie started or stopped */
void scene_music_movie_changed(void) { music_update(); }

/* scene_EnableMusic (LapTrap's music option) */
void scene_music_enable(int on) {
    g_music_enabled = on ? 1 : 0;
    if (!on) music_stop(); else if (!g_music_handle) music_start();
}

void scene_music_pause(int p) {
    g_music_paused = p;
    music_update();
}

static void sp_destroy(Obj *o) {
    ScenePort **pp;
    for (pp = &g_scene_ports; *pp; pp = &(*pp)->next)
        if (&(*pp)->obj == o) { *pp = (*pp)->next; break; }
}

static int sp_set(Obj *o, const char *prop, Msg *m, const char *value) {
    if (!strcmp(prop, "backgroundMusicID")) {
        int id = atoi(value);
        if (id != g_music_id || !g_music_handle) { g_music_id = id; music_start(); }
        return 1;
    }
    if (!strcmp(prop, "backgroundMusicVolume")) {
        g_music_volume = atoi(value);
        if (g_music_handle) snd_set_volume(g_music_handle, g_music_volume);
        return 1;
    }
    if (!strcmp(prop, "isBackgroundMusicEnabled")) {
        g_music_enabled = atoi(value) != 0;
        if (!g_music_enabled) music_stop(); else if (!g_music_handle) music_start();
        return 1;
    }
    return wp_set(o, prop, m, value);
}

static int sp_get(Obj *o, const char *prop, Msg *m, char *out, int outsz) {
    if (!strcmp(prop, "backgroundMusicID")) { out_int(out, outsz, g_music_id); return 1; }
    if (!strcmp(prop, "backgroundMusicVolume")) { out_int(out, outsz, g_music_volume); return 1; }
    if (!strcmp(prop, "isBackgroundMusicEnabled")) { out_int(out, outsz, g_music_enabled); return 1; }
    return wp_get(o, prop, m, out, outsz);
}

static int sp_play(Obj *o, const char *method, Msg *m) {
    if (!strcmp(method, "pauseBackgroundMusic")) { scene_music_pause(1); return 1; }
    if (!strcmp(method, "resumeBackgroundMusic")) { scene_music_pause(0); return 1; }
    if (!strcmp(method, "startBackgroundMusic")) { g_music_enabled = 1; music_start(); return 1; }
    if (!strcmp(method, "stopBackgroundMusic")) { music_stop(); return 1; }
    return wp_play(o, method, m);
}

static const ObjClass class_RScenePort = { "RScenePort", NULL, sp_destroy, sp_set, sp_get, sp_play };
static Obj *new_RScenePort(Msg *m) {
    ScenePort *s = (ScenePort *)obj_new(&class_RScenePort, sizeof(ScenePort));
    (void)m;
    s->next = g_scene_ports;
    g_scene_ports = s;
    return &s->obj;
}

void scene_broadcast(const char *event) {
    ScenePort *s, *n;
    for (s = g_scene_ports; s; s = n) { n = s->next; obj_fire(&s->obj, event); }
}

void scene_background_clicked(void) { scene_broadcast("backgroundClicked"); }

/* ======================= RKbdInp ======================= */

typedef struct Kbd { Obj obj; char key[32]; struct Kbd *next; } Kbd;
static Kbd *g_kbds;

static void kbd_destroy(Obj *o) {
    Kbd **pp;
    for (pp = &g_kbds; *pp; pp = &(*pp)->next)
        if (&(*pp)->obj == o) { *pp = (*pp)->next; break; }
    plat_text_input(g_kbds != NULL);
}
static int kbd_get(Obj *o, const char *prop, Msg *m, char *out, int outsz) {
    (void)m;
    if (!strcmp(prop, "key")) { out_str(out, outsz, ((Kbd *)o)->key); return 1; }
    return 0;
}
static const ObjClass class_RKbdInp = { "RKbdInp", NULL, kbd_destroy, NULL, kbd_get, NULL };
static Obj *new_RKbdInp(Msg *m) {
    Kbd *k = (Kbd *)obj_new(&class_RKbdInp, sizeof(Kbd));
    (void)m;
    k->next = g_kbds;
    g_kbds = k;
    plat_text_input(1);
    return &k->obj;
}

/* key names from RKbdInp: "Ctrl-" + Backspace Tab Enter Esc PageUp PageDown End Home Left Up Right Down
   Insert Delete Pause F1..F12, else the character */
static void key_name(int key, int mods, char *out, int outsz) {
    const char *n = NULL;
    char tmp[16];
    switch (key) {
    case KEY_BACKSPACE: n = "Backspace"; break;
    case KEY_TAB: n = "Tab"; break;
    case KEY_RETURN: case KEY_ENTER: n = "Enter"; break;
    case KEY_ESCAPE: n = "Esc"; break;
    case KEY_LEFT: n = "Left"; break;
    case KEY_RIGHT: n = "Right"; break;
    case KEY_UP: n = "Up"; break;
    case KEY_DOWN: n = "Down"; break;
    case KEY_DELETE: n = "Delete"; break;
    default:
        tmp[0] = (char)((mods & 2) ? toupper(key) : key); tmp[1] = 0; n = tmp;
    }
    snprintf(out, (size_t)outsz, "%s%s", (mods & 2) ? "Ctrl-" : "", n);
}

extern int g_keys_blocked;   /* an RDialog is open: the window's key link is cleared (dialog.c) */

void input_key(int key, int mods) {
    Kbd *k, *n;
    char name[32];
    if (g_keys_blocked) return;
    key_name(key, mods, name, sizeof name);
    for (k = g_kbds; k; k = n) {
        n = k->next;
        snprintf(k->key, sizeof k->key, "%s", name);
        obj_fire(&k->obj, "keyPressed");
    }
    if (key == KEY_SPACE) scene_broadcast("spacebarPressed");
    else if (key == KEY_RETURN || key == KEY_ENTER) scene_broadcast("returnPressed");
}

void ports_register(void) {
    player_register();
    class_register("RScenePort", new_RScenePort);
    class_register("RKbdInp", new_RKbdInp);
    movie_register();
}
