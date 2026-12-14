/* RLapTrap: the LapTrap menu robot (RLapTrap::RLapTrap 004327d5, laptrap_ShowMenu 0043469d,
   laptrap_AddButton 00432dc7, laptrap_ShowCairoMapScreen 00434c1f, laptrap_ShowOasisMapScreen 0043525b,
   laptrap_State7730 004365e4, laptrap_State774a/774b, laptrap_PlaySoundThen 004369c9, laptrap_PickIdle
   00432f6c). Script: gLaptrap=RLapTrap z [location]; events 'closed' and 'locationSelected';
   'get gLaptrap selectedLocation'.
   Parts: 1 = full-screen catcher (a click outside the robot closes it), 2 = the screen and its buttons. */
#include "multi.h"
#include "anim.h"
#include "sound.h"
#include "mps.h"
#include "platform.h"

const char *location_name(int id);
int location_id(const char *name);
int wp_get(Obj *o, const char *prop, Msg *m, char *out, int outsz);
int wp_set(Obj *o, const char *prop, Msg *m, const char *value);
void scene_music_enable(int on);
Trinket *rtext_create(const char *text, const char *font, int style, int size, int color, int x, int y, int centered);

typedef struct LapTrap LapTrap;
typedef void (*lt_fn)(LapTrap *lt, int arg);

struct LapTrap {
    Multi m;
    int location;            /* where the player is (DAT_004bef20) */
    int selected;            /* +0x104 selectedLocation */
    int saved_min_z;
    int sound;               /* playing sound handle (playingSoundTag) */
    lt_fn after_sound;       /* afterSoundLink */
    int after_arg;
    u32 next_idle;
};

static int wp_int(const char *prop) {
    char out[64];
    Msg m = { 0, NULL, 0 };
    wp_get(NULL, prop, &m, out, sizeof out);
    return atoi(out);
}
static void wp_put(const char *prop, const char *v) {
    Msg m = { 0, NULL, 0 };
    wp_set(NULL, prop, &m, v);
}

/* ---------- buttons: frames 1 normal, 2 pressed, 3 disabled; the link runs on release inside ---------- */

typedef struct { Anim a; LapTrap *lt; lt_fn fn; int arg; int pressed; } LBtn;

static void lbtn_down(Trinket *t, int x, int y) {
    LBtn *b = (LBtn *)t;
    (void)x; (void)y;
    anim_set_frame(&b->a, 2);
    b->pressed = 1;
    snd_play(0x772b, 0, 100, NULL, NULL);   /* clickSoundID */
}
static void lbtn_up(Trinket *t, int x, int y) {
    LBtn *b = (LBtn *)t;
    int inside = anim_hit(t, x, y);
    if (!b->pressed) return;
    b->pressed = 0;
    anim_set_frame(&b->a, 1);
    if (inside && b->fn) b->fn(b->lt, b->arg);
}
static const TrinketOps lbtn_ops = { anim_draw, anim_hit, anim_tick, lbtn_down, lbtn_up, NULL, NULL, NULL, NULL };

static LBtn *lt_add_button_ex(LapTrap *lt, int seq, lt_fn fn, int arg, int state, int x, int y, int dz, int id) {
    LBtn *b = (LBtn *)anim_create(&class_OMAnimation, sizeof(LBtn), seq, x, y);
    if (!b) return NULL;
    b->a.t.ops = &lbtn_ops;
    b->lt = lt;
    b->fn = fn;
    b->arg = arg;
    b->a.state = AS_PAUSED;
    multi_add_part(&lt->m, &b->a.t, dz, id, 1);
    b->a.t.touchy = state != 3 && fn != NULL;
    anim_set_frame(&b->a, state == 3 ? 3 : 1);
    return b;
}
static LBtn *lt_add_button(LapTrap *lt, int seq, lt_fn fn, int arg, int state, int x, int y) {
    return lt_add_button_ex(lt, seq, fn, arg, state, x, y, 3, 2);
}

/* laptrap_CreateAnimPart: the screen picture; sub-screens hide the scene below the robot (z_Clamp) */
static void lt_screen(LapTrap *lt, int seq, int hide_scene) {
    Anim *a = anim_create(&class_OMAnimation, sizeof(Anim), seq, USE_AO_COORDS, USE_AO_COORDS);
    if (a) {
        multi_add_part(&lt->m, &a->t, 2, 2, 1);
        a->t.touchy = 1;   /* clicks on the robot itself do nothing (they do not reach the catcher) */
    }
    g_win.min_z = hide_scene ? lt->m.t.z + 2 : lt->saved_min_z;
}

/* ---------- sounds ---------- */

static void lt_stop_sound(LapTrap *lt) {
    if (lt->sound) { snd_forget_ctx(lt); snd_stop(lt->sound); lt->sound = 0; }
    lt->after_sound = NULL;
    lt->next_idle = plat_ticks_ms() + 7000;
}

static void lt_sound_done(void *ctx, int h) {
    LapTrap *lt = ctx;
    lt_fn fn = lt->after_sound;
    (void)h;
    if (lt->m.t.obj.dead) return;
    lt->sound = 0;
    lt->after_sound = NULL;
    if (fn) fn(lt, lt->after_arg);
}

static void lt_say(LapTrap *lt, int id, lt_fn then, int arg) {
    lt_stop_sound(lt);
    lt->sound = snd_play(id, 0, 100, lt_sound_done, lt);
    if (!lt->sound) { if (then) then(lt, arg); return; }
    lt->after_sound = then;
    lt->after_arg = arg;
}

static void lt_say_fn(LapTrap *lt, int id) { lt_say(lt, id, NULL, 0); }

/* ---------- links ---------- */

static void lt_fire_closed(LapTrap *lt, int arg) {
    (void)arg;
    lt_stop_sound(lt);
    obj_fire(&lt->m.t.obj, "closed");
}

static void lt_fire_location(LapTrap *lt, int loc) {
    lt->selected = loc;
    lt_stop_sound(lt);
    obj_fire(&lt->m.t.obj, "locationSelected");
}

static void lt_show_menu(LapTrap *lt, int arg);

static void lt_music(LapTrap *lt, int off) {
    (void)lt;
    scene_music_enable(!off);
    wp_put("isBackgroundMusicOff", off ? "1" : "0");
}

static void lt_settings(LapTrap *lt, int arg) {
    (void)arg;
    multi_remove_id(&lt->m, 2);
    lt_stop_sound(lt);
    lt_screen(lt, 0x772f, 1);
    lt_add_button(lt, 0x7730, lt_music, 0, 1, 0x10a, 0x90);
    lt_add_button(lt, 0x7731, lt_music, 1, 1, 0x13f, 0x90);
    lt_add_button(lt, 0x775e, lt_show_menu, 0, 1, USE_AO_COORDS, USE_AO_COORDS);
}

/* the three-page screen behind 0x772e (State774b -> 774a -> 774a_2) */
static void lt_page_b(LapTrap *lt, int arg);
static void lt_page_a(LapTrap *lt, int arg);
static void lt_page_a2(LapTrap *lt, int arg) {
    (void)arg;
    multi_remove_id(&lt->m, 2);
    lt_stop_sound(lt);
    lt_screen(lt, 0x7749, 1);
    lt_add_button(lt, 0x774a, lt_page_a, 0, 1, USE_AO_COORDS, USE_AO_COORDS);
    lt_add_button(lt, 0x775e, lt_show_menu, 0, 1, USE_AO_COORDS, USE_AO_COORDS);
}
static void lt_page_a(LapTrap *lt, int arg) {
    (void)arg;
    multi_remove_id(&lt->m, 2);
    lt_stop_sound(lt);
    lt_screen(lt, 0x7748, 1);
    lt_add_button(lt, 0x774a, lt_page_b, 0, 1, USE_AO_COORDS, USE_AO_COORDS);
    lt_add_button(lt, 0x774b, lt_page_a2, 0, 1, USE_AO_COORDS, USE_AO_COORDS);
    lt_add_button(lt, 0x775e, lt_show_menu, 0, 1, USE_AO_COORDS, USE_AO_COORDS);
}
static void lt_page_b(LapTrap *lt, int arg) {
    (void)arg;
    multi_remove_id(&lt->m, 2);
    lt_stop_sound(lt);
    lt_screen(lt, 0x7747, 1);
    lt_add_button(lt, 0x774b, lt_page_a, 0, 1, USE_AO_COORDS, USE_AO_COORDS);
    lt_add_button(lt, 0x775e, lt_show_menu, 0, 1, USE_AO_COORDS, USE_AO_COORDS);
}

/* MapButton (MapButton::MapButton 004324dc): a place on the map. state 2 = where the player is now,
   1 = visited (visitedCount >= 1), 3 = not visited yet: pressing it only plays LapTrap's line 0x7731 (the global
   link 004bf184 -> laptrap_PlaySound, InvokeMouseDownLink 004326e2). Frame 2 while the pressed pointer is over
   it, else the state's frame (InvokeMouseMoveLink 00432731). */
typedef struct { LBtn b; int state; } MapBtn;

static void mapbtn_down(Trinket *t, int x, int y) {
    MapBtn *mb = (MapBtn *)t;
    (void)x; (void)y;
    if (mb->state == 3) { lt_say(mb->b.lt, 0x7731, NULL, 0); return; }
    lbtn_down(t, x, y);
}
static void mapbtn_move(Trinket *t, int x, int y) {
    MapBtn *mb = (MapBtn *)t;
    if (mb->b.pressed) anim_set_frame(&mb->b.a, anim_hit(t, x, y) ? 2 : mb->state);
}
static void mapbtn_up(Trinket *t, int x, int y) {
    MapBtn *mb = (MapBtn *)t;
    int inside = anim_hit(t, x, y);
    if (!mb->b.pressed) return;
    mb->b.pressed = 0;
    anim_set_frame(&mb->b.a, mb->state);
    if (inside) lt_fire_location(mb->b.lt, mb->b.arg);
}
static const TrinketOps mapbtn_ops = { anim_draw, anim_hit, anim_tick, mapbtn_down, mapbtn_up, mapbtn_move, NULL, NULL, NULL };

static void lt_add_map_button(LapTrap *lt, int seq, int loc) {
    MapBtn *mb = (MapBtn *)anim_create(&class_OMAnimation, sizeof(MapBtn), seq, USE_AO_COORDS, USE_AO_COORDS);
    if (!mb) return;
    mb->b.a.t.ops = &mapbtn_ops;
    mb->b.lt = lt;
    mb->b.arg = loc;
    mb->b.a.state = AS_PAUSED;
    if (loc == lt->location) mb->state = 2;
    else {
        char out[32];
        const char *name = location_name(loc);
        Msg m = { 1, &name, 0 };
        out[0] = 0;
        wp_get(NULL, "visitedCount", &m, out, sizeof out);
        mb->state = atoi(out) < 1 ? 3 : 1;
    }
    multi_add_part(&lt->m, &mb->b.a.t, 3, 2, 1);
    mb->b.a.t.touchy = 1;
    anim_set_frame(&mb->b.a, mb->state);
}

static void lt_map(LapTrap *lt, int oasis) {
    static const int cairo[][2] = { {0x773a, 13}, {0x773b, 15}, {0x773c, 1}, {0x773d, 2}, {0x773e, 3}, {0x773f, 4}, {0x7740, 18} };
    static const int oasis_btns[][2] = { {0x7741, 5}, {0x7742, 6}, {0x7743, 7}, {0x7744, 8}, {0x7745, 16} };
    int i;
    multi_remove_id(&lt->m, 2);
    lt_stop_sound(lt);
    lt_screen(lt, oasis ? 0x7738 : 0x776f, 1);
    if (!oasis) for (i = 0; i < 7; i++) lt_add_map_button(lt, cairo[i][0], cairo[i][1]);
    else for (i = 0; i < 5; i++) lt_add_map_button(lt, oasis_btns[i][0], oasis_btns[i][1]);
    lt_add_button(lt, 0x775e, lt_show_menu, 0, 1, USE_AO_COORDS, USE_AO_COORDS);
    if (!wp_int(oasis ? "seenOasisMap" : "seenCairoMap")) lt_say_fn(lt, oasis ? 0x7730 : 0x772f);
    wp_put(oasis ? "seenOasisMap" : "seenCairoMap", "1");
}

/* ---------- The ClueFinders Club (laptrap_State7754 00433e45): six buttons, each opens a page whose
   button 0x775b comes back (laptrap_State775b .. _6) ---------- */

static void lt_choose_activity(LapTrap *lt, int arg);
static void lt_club(LapTrap *lt, int arg);
static void lt_club_page(LapTrap *lt, int pic) {
    multi_remove_id(&lt->m, 2);
    lt_stop_sound(lt);
    lt_screen(lt, pic, 1);
    lt_add_button(lt, 0x775b, lt_club, 0, 1, USE_AO_COORDS, USE_AO_COORDS);
}
static void lt_club(LapTrap *lt, int arg) {
    static const int pages[][2] = { {0x7754, 0x774e}, {0x7755, 0x774f}, {0x7756, 0x7750}, {0x7757, 0x7751},
                                    {0x7758, 0x7752}, {0x7759, 0x7753} };
    int i;
    (void)arg;
    multi_remove_id(&lt->m, 2);
    lt_stop_sound(lt);
    lt_screen(lt, 0x774d, 1);
    for (i = 0; i < 6; i++) lt_add_button(lt, pages[i][0], lt_club_page, pages[i][1], 1, USE_AO_COORDS, USE_AO_COORDS);
    lt_add_button(lt, 0x775e, lt_show_menu, 0, 1, 0x247, 7);
}

/* ---------- Progress and Levels (laptrap_ShowProgressScreen 004357a1) ----------
   One row per activity: a BigOleButtonGroup (four BigOleButtons, ASEQ 0x7734, x 420 + 24 * k) and an
   AutoLevelCheckBox (ASEQ 0x7735, x 582). A level button's frame is levelColor * 16 + (level - 1) * 4 +
   (current ? 2 : 0) + 1, one more while pressed under the pointer (BigOleButton 004315c4). */

static int wp_int_args(const char *prop, const char *a1, const char *a2) {
    char out[64];
    const char *argv[2];
    Msg m;
    int n = 0;
    if (a1) argv[n++] = a1;
    if (a2) argv[n++] = a2;
    m.argc = n; m.argv = argv; m.pos = 0;
    out[0] = 0;
    wp_get(NULL, prop, &m, out, sizeof out);
    return atoi(out);
}

typedef struct LvGroup { const char *act; int level; int confirmed; struct PBtn *btn[4]; int color[4]; } LvGroup;
typedef struct PBtn { Anim a; LapTrap *lt; LvGroup *g; int k; int checkbox; int checked; int pressed; } PBtn;

static LvGroup g_groups[14];
static LvGroup *g_pending;   /* the group waiting for the dialog's answer */
static int g_pending_level;

static int pbtn_frame(PBtn *b, int hot) {
    if (b->checkbox) return (b->checked != 0) == (hot != 0) ? 2 : 1;   /* AutoLevelCheckBox: 1 checked, 2 not; swapped while pressed */
    return b->g->color[b->k] * 16 + b->k * 4 + (b->g->level == b->k + 1 ? 2 : 0) + 1 + (hot ? 1 : 0);
}
static void pbtn_refresh(PBtn *b) { anim_set_frame(&b->a, pbtn_frame(b, 0)); }

/* laptrap_ShowCurrentLevel 00431d56: highlight the chosen level and store it */
static void lv_show_current(LvGroup *g, int level) {
    char v[8];
    const char *argv[1];
    Msg m;
    int k;
    g->level = level;
    for (k = 0; k < 4; k++) if (g->btn[k] && !g->btn[k]->a.t.obj.dead) pbtn_refresh(g->btn[k]);
    snprintf(v, sizeof v, "%d", level);
    argv[0] = g->act; m.argc = 1; m.argv = argv; m.pos = 0;
    wp_set(NULL, "currentLevel", &m, v);
    g->confirmed = 1;
}

/* RDialog 0x7769 / 0x776a with Yes (0x7763) and No (0x7764): a full-screen hotspot keeps the clicks
   (laptrap_OnPanelClosed_cb 00431e36 removes it; Yes applies the level) */
static const TrinketOps blocker_ops = { NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL };
static void lt_dialog_answer(LapTrap *lt, int code) {
    LvGroup *g = g_pending;
    multi_remove_id(&lt->m, 5);
    g_pending = NULL;
    if (code == 0x7763 && g) lv_show_current(g, g_pending_level);
}
static void lt_dialog(LapTrap *lt, int pic, LvGroup *g, int level) {
    Trinket *blk = (Trinket *)obj_new(&class_OMTrinket, sizeof(Trinket));
    Anim *a;
    trinket_init(blk, &blocker_ops, 0, 0, SCREEN_W, SCREEN_H, 0);
    trinket_attach(blk);
    multi_add_part(&lt->m, blk, 5, 5, 1);
    blk->touchy = 1;
    a = anim_create(&class_OMAnimation, sizeof(Anim), pic, USE_AO_COORDS, USE_AO_COORDS);
    if (a) { multi_add_part(&lt->m, &a->t, 7, 5, 1); a->t.touchy = 1; }
    lt_add_button_ex(lt, 0x7763, lt_dialog_answer, 0x7763, 1, USE_AO_COORDS, USE_AO_COORDS, 8, 5);
    lt_add_button_ex(lt, 0x7764, lt_dialog_answer, 0x7764, 1, USE_AO_COORDS, USE_AO_COORDS, 8, 5);
    g_pending = g;
    g_pending_level = level;
}

/* laptrap_SetLevel 00431e5a: changing the level of the activity the player is in (not yet solved, for
   PWS1 / PWS2 / OMA) asks first, once per visit of the screen; CMA asks in practice mode at CMA, or when
   it was visited and is not solved */
static void lv_set_level(LapTrap *lt, LvGroup *g, int level) {
    int ask = 0;
    if (wp_int_args("currentLevel", g->act, NULL) == level) return;
    if (!strcmp(g->act, "CMA")) {
        if (!g->confirmed &&
            ((!wp_int_args("inGame", NULL, NULL) && lt->location == 0x12) ||
             (wp_int_args("visitedCount", "CMA", NULL) > 0 && !wp_int_args("CMASolved", NULL, NULL))))
            ask = 0x776a;
    } else if (location_id(g->act) == lt->location && !g->confirmed) {
        ask = 0x7769;
        if (!strcmp(g->act, "PWS1") && wp_int_args("PWS1Solved", NULL, NULL)) ask = 0;
        if (!strcmp(g->act, "PWS2") && wp_int_args("PWS2Solved", NULL, NULL)) ask = 0;
        if (!strcmp(g->act, "OMA") && wp_int_args("OMASolved", NULL, NULL)) ask = 0;
    }
    if (ask) lt_dialog(lt, ask, g, level);
    else lv_show_current(g, level);
}

static void pbtn_down(Trinket *t, int x, int y) {
    PBtn *b = (PBtn *)t;
    (void)x; (void)y;
    b->pressed = 1;
    anim_set_frame(&b->a, pbtn_frame(b, 1));
}
static void pbtn_move(Trinket *t, int x, int y) {
    PBtn *b = (PBtn *)t;
    if (b->pressed) anim_set_frame(&b->a, pbtn_frame(b, anim_hit(t, x, y)));
}
static void pbtn_up(Trinket *t, int x, int y) {
    PBtn *b = (PBtn *)t;
    int inside = anim_hit(t, x, y);
    if (!b->pressed) return;
    b->pressed = 0;
    if (inside && b->checkbox) {   /* AutoLevelCheckBox::InvokeMouseUpLink 0043243a */
        const char *argv[1];
        Msg m;
        b->checked = !b->checked;
        argv[0] = b->g->act; m.argc = 1; m.argv = argv; m.pos = 0;
        wp_set(NULL, "isAutoLevelingEnabled", &m, b->checked ? "1" : "0");
    }
    pbtn_refresh(b);
    if (inside && !b->checkbox) lv_set_level(b->lt, b->g, b->k + 1);
}
static const TrinketOps pbtn_ops = { anim_draw, anim_hit, anim_tick, pbtn_down, pbtn_up, pbtn_move, NULL, NULL, NULL };

static PBtn *lt_add_pbtn(LapTrap *lt, int seq, int x, int y, LvGroup *g, int k, int checkbox) {
    PBtn *b = (PBtn *)anim_create(&class_OMAnimation, sizeof(PBtn), seq, x, y);
    if (!b) return NULL;
    b->a.t.ops = &pbtn_ops;
    b->a.state = AS_PAUSED;
    b->lt = lt; b->g = g; b->k = k; b->checkbox = checkbox;
    multi_add_part(&lt->m, &b->a.t, 3, 2, 1);
    b->a.t.touchy = 1;
    return b;
}

static void lt_progress(LapTrap *lt, int arg) {
    static const char *acts[14] = { "CWS1", "CWS2", "OWS1", "PWS1", "CBA1", "CWS3", "OWS2", "OWS4", "PWS2", "CWS4",
                                    "OWS3", "CBA2", "OMA", "CMA" };
    static const int rows[14] = { 0x45, 0x55, 0x65, 0x75, 0x85, 0xab, 0xbb, 0xcb, 0xdb, 0x105, 0x115, 0x13a, 0x14a, 0x16f };
    char title[96], name[64];
    Msg none = { 0, NULL, 0 };
    Trinket *t;
    int i, k;
    (void)arg;
    multi_remove_id(&lt->m, 2);
    multi_remove_id(&lt->m, 5);
    g_pending = NULL;
    lt_stop_sound(lt);
    lt_screen(lt, 0x7733, 1);
    name[0] = 0;
    wp_get(NULL, "playerName", &none, name, sizeof name);
    snprintf(title, sizeof title, "Progress and Levels for %s", name);
    t = rtext_create(title, "Chicago", 0, 14, 10, 0x140, 0xb, 1);
    multi_add_part(&lt->m, t, 3, 2, 1);
    for (i = 0; i < 14; i++) {
        LvGroup *g = &g_groups[i];
        PBtn *cb;
        memset(g, 0, sizeof *g);
        g->act = acts[i];
        g->level = wp_int_args("currentLevel", acts[i], NULL);
        for (k = 0; k < 4; k++) {
            char lv[4];
            snprintf(lv, sizeof lv, "%d", k + 1);
            g->color[k] = wp_int_args("levelColor", lv, acts[i]);
            g->btn[k] = lt_add_pbtn(lt, 0x7734, 0x1a4 + k * 0x18, rows[i], g, k, 0);
            if (g->btn[k]) pbtn_refresh(g->btn[k]);
        }
        cb = lt_add_pbtn(lt, 0x7735, 0x246, rows[i], g, 0, 1);
        if (cb) { cb->checked = wp_int_args("isAutoLevelingEnabled", acts[i], NULL); pbtn_refresh(cb); }
    }
    lt_add_button(lt, 0x775e, lt_show_menu, 0, 1, USE_AO_COORDS, USE_AO_COORDS);
    if (!wp_int("inGame")) lt_add_button(lt, 0x7737, lt_choose_activity, 0, 1, USE_AO_COORDS, USE_AO_COORDS);
    if (!wp_int("seenProgressLevels")) lt_say_fn(lt, 0x772e);
    wp_put("seenProgressLevels", "1");
}

/* Quit Game: save the players and leave (the original asks through the app's quit link) */
void save_write(void);
extern int g_quit_requested;
static void lt_quit(LapTrap *lt, int arg) {
    (void)arg;
    lt_stop_sound(lt);
    save_write();
    g_quit_requested = 1;
}

/* ---------- Choose an Activity, practice mode (laptrap_ShowIcon 00432fee) ----------
   Screen 0x775c; one button 0x775d per activity at x 0x52. The activity the player is in closes LapTrap,
   any other fires locationSelected. Then Menu (0x775e), Progress and Levels (0x775f), Sign In (0x7760). */
static void lt_pick_activity(LapTrap *lt, int loc) {
    if (loc == lt->location) lt_fire_closed(lt, 0);
    else lt_fire_location(lt, loc);
}
static void lt_choose_activity(LapTrap *lt, int arg) {
    static const int acts[12][2] = { {1, 0x59}, {2, 0x6b}, {5, 0x7d}, {9, 0x8f}, {3, 0xb7}, {6, 0xc9}, {8, 0xdb},
                                     {10, 0xed}, {4, 0x116}, {7, 0x128}, {19, 0x14f}, {18, 0x17a} };
    int i;
    (void)arg;
    multi_remove_id(&lt->m, 2);
    multi_remove_id(&lt->m, 5);
    g_pending = NULL;
    lt_stop_sound(lt);
    lt_screen(lt, 0x775c, 1);
    for (i = 0; i < 12; i++) lt_add_button(lt, 0x775d, lt_pick_activity, acts[i][0], 1, 0x52, acts[i][1]);
    lt_add_button(lt, 0x775e, lt_show_menu, 0, 1, USE_AO_COORDS, USE_AO_COORDS);
    lt_add_button(lt, 0x775f, lt_progress, 0, 1, USE_AO_COORDS, USE_AO_COORDS);
    lt_add_button(lt, 0x7760, lt_fire_location, 46, 1, USE_AO_COORDS, USE_AO_COORDS);
}

static int in_cairo(int loc) {
    return (loc >= 1 && loc <= 4) || loc == 12 || loc == 13 || loc == 15 || loc == 18 || (loc >= 21 && loc <= 33);
}
static int in_oasis(int loc) {
    return (loc >= 5 && loc <= 8) || loc == 16 || (loc >= 34 && loc <= 40);
}

static void lt_show_menu(LapTrap *lt, int arg) {
    (void)arg;
    multi_remove_id(&lt->m, 2);
    lt_stop_sound(lt);
    lt_screen(lt, 0x7725, 0);
    lt_add_button(lt, 0x7726, lt_quit, 0, 1, USE_AO_COORDS, USE_AO_COORDS);             /* Quit Game */
    lt_add_button(lt, 0x7727, lt_fire_closed, 0, 1, USE_AO_COORDS, USE_AO_COORDS);      /* Return to Game */
    lt_add_button(lt, 0x7728, lt_fire_location, 46, 1, USE_AO_COORDS, USE_AO_COORDS);  /* Sign In */
    lt_add_button(lt, 0x7729, lt_settings, 0, 1, USE_AO_COORDS, USE_AO_COORDS);        /* Settings */
    if (!wp_int("inGame")) lt_add_button(lt, 0x772b, lt_choose_activity, 0, 1, USE_AO_COORDS, USE_AO_COORDS);
    else if (in_cairo(lt->location)) lt_add_button(lt, 0x772a, lt_map, 0, 1, USE_AO_COORDS, USE_AO_COORDS);
    else if (in_oasis(lt->location)) lt_add_button(lt, 0x772a, lt_map, 1, 1, USE_AO_COORDS, USE_AO_COORDS);
    else lt_add_button(lt, 0x772a, NULL, 0, 3, USE_AO_COORDS, USE_AO_COORDS);
    lt_add_button(lt, 0x772c, lt_club, 0, 1, USE_AO_COORDS, USE_AO_COORDS);           /* The ClueFinders Club */
    lt_add_button(lt, 0x772d, lt_progress, 0, 1, USE_AO_COORDS, USE_AO_COORDS);       /* Progress and Levels */
    lt_add_button(lt, 0x772e, lt_page_b, 0, 1, USE_AO_COORDS, USE_AO_COORDS);         /* Credits */
    if (!wp_int("inGame") && !wp_int("seenLapTrapInPractice")) {
        lt_say_fn(lt, 0x772a);
        wp_put("seenLapTrapInPractice", "1");
    }
}

/* ---------- the object ---------- */

static void lt_catcher_down(Trinket *t, int x, int y) {
    LapTrap *lt = (LapTrap *)t->owner;
    (void)x; (void)y;
    if (lt && !lt->m.t.obj.dead) lt_fire_closed(lt, 0);
}
static const TrinketOps catcher_ops = { NULL, NULL, NULL, lt_catcher_down, NULL, NULL, NULL, NULL, NULL };

static void lt_tick(Trinket *t, u32 now) {
    LapTrap *lt = (LapTrap *)t;
    multi_tick(t, now);
    /* laptrap_PickIdle: an idle remark when nothing has happened for 7 s */
    if ((s32)(now - lt->next_idle) > 0) {
        if (!lt->sound) lt_say(lt, 0x7726 + rand() % 3, NULL, 0);
        else lt->next_idle = now + 7000;
    }
}

static void lt_destroy(Obj *o) {
    LapTrap *lt = (LapTrap *)o;
    lt_stop_sound(lt);
    snd_forget_ctx(lt);
    g_win.min_z = lt->saved_min_z;
    multi_destroy(o);
}

static int lt_get(Obj *o, const char *prop, Msg *m, char *out, int outsz) {
    LapTrap *lt = (LapTrap *)o;
    (void)m;
    if (!strcmp(prop, "selectedLocation")) { out_str(out, outsz, location_name(lt->selected)); return 1; }
    return multi_get(o, prop, m, out, outsz);
}

static const TrinketOps lt_ops = { NULL, NULL, lt_tick, NULL, NULL, NULL, multi_on_offset, multi_on_visible, multi_on_z };
static const ObjClass class_RLapTrap = { "RLapTrap", &class_OMMultiTrinket, lt_destroy, NULL, lt_get, multi_play };

static Obj *new_RLapTrap(Msg *m) {
    int z = msg_next_int(m);
    const char *loc = msg_next(m);
    LapTrap *lt = (LapTrap *)obj_new(&class_RLapTrap, sizeof(LapTrap));
    Trinket *catcher;
    multi_init(&lt->m, &lt_ops, z);
    lt->m.parts_touchy = 1;
    lt->m.t.touchy = 0;
    lt->saved_min_z = g_win.min_z;
    if (loc[0]) lt->location = location_id(loc);
    else {
        char cur[32];
        Msg none = { 0, NULL, 0 };
        wp_get(NULL, "currentLocation", &none, cur, sizeof cur);
        lt->location = location_id(cur);
    }
    trinket_attach(&lt->m.t);
    /* part 1: the full-screen catcher */
    catcher = (Trinket *)obj_new(&class_OMTrinket, sizeof(Trinket));
    trinket_init(catcher, &catcher_ops, 0, 0, SCREEN_W, SCREEN_H, 0);
    trinket_attach(catcher);
    multi_add_part(&lt->m, catcher, 1, 1, 1);
    catcher->touchy = 1;
    if (!wp_int("inGame")) {
        /* practice mode opens on Choose an Activity; the first time, 0x7732 follows the greeting */
        lt_choose_activity(lt, 0);
        if (!wp_int("seenChooseActivity")) lt_say(lt, 0x7725, lt_say_fn, 0x7732);
        else lt_say(lt, 0x7725, NULL, 0);
        wp_put("seenChooseActivity", "1");
    } else {
        lt_show_menu(lt, 0);
        if (!wp_int("seenLapTrapInGame")) lt_say(lt, 0x7725, lt_say_fn, 0x7729);
        else lt_say(lt, 0x7725, NULL, 0);
        wp_put("seenLapTrapInGame", "1");
    }
    lt->next_idle = plat_ticks_ms() + 7000;
    return &lt->m.t.obj;
}

void laptrap_register(void) { class_register("RLapTrap", new_RLapTrap); }
