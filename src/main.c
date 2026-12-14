/* CF4 engine main loop: input -> scripts -> actions/animations -> render. */
#include "common.h"
#include "platform.h"
#include "rsc.h"
#include "mps.h"
#include "trinket.h"
#include "action.h"
#include "sound.h"

void anim_register(void);
void text_register(void);
void ports_register(void);
void cmds_register(void);
void multi_register(void);
void character_register(void);
void laptrap_register(void);
void puzzle_register(void);
void backpack_register(void);
void map_register(void);
void pento_register(void);
void trigger_register(void);
void dialog_register(void);
void triggers_tick(u32 now);
void input_key(int key, int mods);
const u8 *cursor_compose(u32 now);
void cursor_restore(void);
extern int g_quit_requested;

int main(int argc, char **argv) {
    const char *start = "STARTUP.MPS";
    int i;
    for (i = 1; i < argc; i++)
        if (!strcmp(argv[i], "--script") && i + 1 < argc) start = argv[++i];
    if (plat_init(argc, argv) != 0) return 1;
    srand(plat_ticks_ms() ^ 0x5EED);
    rsc_init();
    snd_init();
    win_init();
    mps_init();
    anim_register();
    text_register();
    ports_register();
    cmds_register();
    actions_register();
    multi_register();
    character_register();
    laptrap_register();
    puzzle_register();
    backpack_register();
    map_register();
    pento_register();
    trigger_register();
    dialog_register();
    if (strcmp(start, "STARTUP.MPS")) { void player_debug_start(void); player_debug_start(); }
    if (!mps_load(start)) { plat_shutdown(); return 1; }

    while (!plat_should_quit() && !g_quit_requested) {
        PlatEvent e;
        u32 now = plat_ticks_ms();
        while (plat_poll_event(&e)) {
            if (e.type == EV_QUIT) g_quit_requested = 1;
            else if (g_win.blackout && (e.type == EV_MOUSEDOWN || e.type == EV_KEYDOWN)) continue;   /* flushed at EndTransition */
            else if (e.type == EV_KEYDOWN) input_key(e.key, e.mods);
            else win_mouse(e.type, e.x, e.y, now);
        }
        mps_run_slice(20000);
        mps_tick_timers(now);
        actions_tick(now);
        triggers_tick(now);
        win_tick(now);
        snd_poll();
        if (mps_switch_pending()) {
            win_clear_trinkets();
            mps_do_pending_switch();
        }
        win_render();
        plat_present(cursor_compose(plat_ticks_ms()), g_win.pal);
        cursor_restore();
        plat_sleep_ms(16);
    }
    /* WinMain ends with worldport_SaveAndClose (004535d4): the players are written however the game ends
       (Exit Game on the sign-in screen after deleting a player, for example) */
    { void save_write(void); save_write(); }
    snd_shutdown();
    rsc_shutdown();
    plat_shutdown();
    return 0;
}
