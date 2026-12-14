/* Platform layer: everything that differs between the headless test build, Windows and the PS2. */
#ifndef CF4_PLATFORM_H
#define CF4_PLATFORM_H

#include <stdarg.h>
#include "common.h"

enum {
    EV_NONE = 0,
    EV_MOUSEDOWN, EV_MOUSEUP, EV_MOUSEMOVE,
    EV_KEYDOWN,      /* key = KEY_* or a character code */
    EV_QUIT
};

/* key codes for EV_KEYDOWN beyond plain characters */
enum {
    KEY_BACKSPACE = 8, KEY_TAB = 9, KEY_RETURN = 13, KEY_ESCAPE = 27, KEY_SPACE = 32,
    KEY_DELETE = 127,
    KEY_LEFT = 0x100, KEY_RIGHT, KEY_UP, KEY_DOWN, KEY_ENTER /* keypad */
};

typedef struct {
    int type;
    int x, y;      /* mouse position in 640x480 screen coordinates */
    int key;       /* EV_KEYDOWN */
    int mods;      /* 1 shift, 2 ctrl, 4 alt */
} PlatEvent;

int  plat_init(int argc, char **argv);   /* sets g_data_root; returns 0 on success */
void plat_shutdown(void);
void plat_vlog(int level, const char *fmt, va_list ap);
int  plat_find_file_ci(const char *subdir, const char *name, char *out, size_t outsz);
/* list the files in <data root>/<subdir>: calls fn(name) for each entry; returns the count */
int  plat_list_dir(const char *subdir, void (*fn)(const char *name, void *ctx), void *ctx);

/* where 4THADV.DAT (players) is read and written */
const char *plat_save_path(void);

u32  plat_ticks_ms(void);
void plat_sleep_ms(int ms);
int  plat_poll_event(PlatEvent *e);

/* Show a 640x480 8-bit frame. palette = 256 x {r,g,b}. */
void plat_present(const u8 *pixels, const u8 *palette);

/* Audio: the platform pulls mono signed 16-bit samples at 22050 Hz from this callback. */
typedef void (*plat_audio_fn)(s16 *out, int frames);
void plat_audio_start(plat_audio_fn fn);
void plat_audio_lock(void);
void plat_audio_unlock(void);

/* The game is waiting for typed input (an RKbdInp object exists): consoles can show an on-screen keyboard. */
void plat_text_input(int wanted);
/* The player clicked where a name is typed: open the on-screen keyboard (only while text is wanted). */
void plat_text_open(void);

/* 1 when the engine drew the game's own cursor into the frame (or hid it during a movie): the platform
   must not draw its fallback arrow. 0: no game cursor graphics, the platform draws its own. */
void plat_cursor_drawn(int drawn);

/* Headless/debug: true once the platform wants the engine to stop (input script finished, window closed). */
int  plat_should_quit(void);

#endif
