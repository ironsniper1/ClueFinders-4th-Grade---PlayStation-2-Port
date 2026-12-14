/* Bare script commands (mps_RegisterCommand): cmd_Scene 0044a66f, cmd_RandomNumber 0044a5c4, ... */
#include "trinket.h"
#include "rsc.h"
#include "sound.h"
#include "mps.h"
#include "platform.h"

extern void scene_music_pause(int p);

static void cmd_CacheDLL(Msg *m) {
    const char *name = msg_next(m), *a = msg_next(m), *b = msg_next(m), *c = msg_next(m);
    /* CacheDLL name [preload lock keep]: locked/kept archives survive UncacheAllDLLs */
    rsc_load_archive(name, atoi(b) || atoi(c));
    (void)a;
}
static void cmd_UncacheDLL(Msg *m) { rsc_unload_archive(msg_next(m)); }
static void cmd_UncacheAllDLLs(Msg *m) { (void)m; rsc_unload_all(0); }
static void cmd_ActivateDLL(Msg *m) { rsc_load_archive(msg_next(m), 0); }
static void cmd_DeactivateDLL(Msg *m) { (void)m; }

static void cmd_Scene(Msg *m) {
    const char *a = msg_next(m), *b = msg_next(m);
    int id = atoi(a);
    win_set_background(id, b[0] ? atoi(b) : id);
}

static int random_index_except(int n, int except) {
    int r;
    if (n <= 1) return 0;
    do r = rand() % n; while (r == except);
    return r;
}

static void cmd_RandomNumber(Msg *m) {
    int lo = msg_next_int(m), hi = msg_next_int(m);
    const char *ex = msg_next(m);
    if (lo == hi) { mps_set_result_int(lo); return; }
    if (hi < lo) { int t = lo; lo = hi; hi = t; }
    mps_set_result_int(lo + random_index_except(hi - lo + 1, ex[0] ? atoi(ex) - lo : -1));
}

static void cmd_IntersectTest(Msg *m) {
    Obj *a = mps_lookup_object(msg_next(m)), *b = mps_lookup_object(msg_next(m));
    int r = 0;
    if (a && b && obj_is_a(a, &class_OMTrinket) && obj_is_a(b, &class_OMTrinket))
        r = trinket_intersects((Trinket *)a, (Trinket *)b);
    mps_set_result_int(r);
}

static void cmd_PlaySound(Msg *m) {
    int id = msg_next_int(m);
    const char *l = msg_next(m);
    mps_set_result_int(snd_play(id, l[0] ? atoi(l) : 0, 100, NULL, NULL));
}
static void cmd_KillSound(Msg *m) { const char *h = msg_next(m); if (h[0]) snd_stop(atoi(h)); else snd_stop_all(); }
static void cmd_PauseSound(Msg *m) { snd_pause(msg_next_int(m), 1); }
static void cmd_ResumeSound(Msg *m) { snd_pause(msg_next_int(m), 0); }

/* cmd_StartTransition 0044a716: busy cursor, effects_Reset (the screen goes black and stays black: nothing is
   presented until EndTransition), pause the music, save_WriteAll. cmd_EndTransition 0044a4b4: effects_Finish
   (the new scene appears at once; with an argument, e.g. 'EndTransition playMovie', on the next frame) and the
   input queued meanwhile is dropped (app_FlushInputMessages: main.c ignores clicks and keys while black),
   resume the music, normal cursor. cmd_GoToBlack 0044a521 is effects_Reset alone. */
void save_write(void);
static void cmd_StartTransition(Msg *m) {
    (void)m;
    g_win.busy = 1;
    g_win.blackout = 1;
    g_win.frozen = 0;
    scene_music_pause(1);
    save_write();
}
static void cmd_EndTransition(Msg *m) { (void)m; g_win.blackout = 0; g_win.busy = 0; scene_music_pause(0); }
static void cmd_FreezeScreen(Msg *m) { g_win.frozen = msg_next_int(m) ? 1 : 0; }
/* cmd_DisplayScreen 0044a4a7 is effects_Finish: it ends a GoToBlack (OHUB's next room: GoToBlack .. DisplayScreen) */
static void cmd_DisplayScreen(Msg *m) { (void)m; g_win.frozen = 0; g_win.blackout = 0; }
static void cmd_GoToBlack(Msg *m) { (void)m; g_win.blackout = 1; g_win.frozen = 0; }
static void cmd_RestorePalette(Msg *m) { (void)m; }
static void cmd_SetDoubleClicksEnabled(Msg *m) { g_win.dblclicks = msg_next_int(m); }
static void cmd_Nop(Msg *m) { (void)m; }
static void cmd_MessageBox(Msg *m) { LOGI("MessageBox: %s\n", msg_next(m)); mps_set_result_int(1); }

void cmds_register(void) {
    cmd_register("CacheDLL", cmd_CacheDLL);
    cmd_register("UncacheDLL", cmd_UncacheDLL);
    cmd_register("UncacheAllDLLs", cmd_UncacheAllDLLs);
    cmd_register("ActivateDLL", cmd_ActivateDLL);
    cmd_register("DeactivateDLL", cmd_DeactivateDLL);
    cmd_register("DeactivateAllDLLs", cmd_Nop);
    cmd_register("Scene", cmd_Scene);
    cmd_register("RandomNumber", cmd_RandomNumber);
    cmd_register("IntersectTest", cmd_IntersectTest);
    cmd_register("PlaySound", cmd_PlaySound);
    cmd_register("KillSound", cmd_KillSound);
    cmd_register("PauseSound", cmd_PauseSound);
    cmd_register("ResumeSound", cmd_ResumeSound);
    cmd_register("StartTransition", cmd_StartTransition);
    cmd_register("EndTransition", cmd_EndTransition);
    cmd_register("FreezeScreen", cmd_FreezeScreen);
    cmd_register("DisplayScreen", cmd_DisplayScreen);
    cmd_register("GoToBlack", cmd_GoToBlack);
    cmd_register("RestorePalette", cmd_RestorePalette);
    cmd_register("SetDoubleClicksEnabled", cmd_SetDoubleClicksEnabled);
    cmd_register("SetCorralTrinketNormalization", cmd_Nop);
    cmd_register("SetUseEmbeddedAnimationCoordinates", cmd_Nop);
    cmd_register("SetAnswerGoHomeSound", cmd_Nop);
    cmd_register("SetAnswerPickUpSound", cmd_Nop);
    cmd_register("SetAnswerSnapSound", cmd_Nop);
    cmd_register("OpenFile", cmd_Nop);
    cmd_register("CloseFile", cmd_Nop);
    cmd_register("WriteToFile", cmd_Nop);
    cmd_register("MessageBox", cmd_MessageBox);
}
