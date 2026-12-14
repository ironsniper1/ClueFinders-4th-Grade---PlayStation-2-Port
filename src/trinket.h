/* On-screen objects (OMTrinket) and the game window (OMTrinketWindow): z-ordered list, drawing,
   mouse routing (notes\OBJECT_MODEL.md, notes\RENDERING.md). */
#ifndef CF4_TRINKET_H
#define CF4_TRINKET_H

#include "obj.h"
#include "aseq.h"

typedef struct Trinket Trinket;

typedef struct TrinketOps {
    void (*draw)(Trinket *t, u8 *fb, const ClipRect *clip);
    int (*hit)(Trinket *t, int x, int y);          /* default: inside bounds */
    void (*tick)(Trinket *t, u32 now);
    void (*on_down)(Trinket *t, int x, int y);     /* C-level links (OMLink), after the script event */
    void (*on_up)(Trinket *t, int x, int y);
    void (*on_move)(Trinket *t, int x, int y);     /* while captured */
    void (*on_offset)(Trinket *t, int dx, int dy); /* after the trinket moved (multi-part owners move parts) */
    void (*on_visible)(Trinket *t, int v);
    void (*on_z)(Trinket *t, int z);
} TrinketOps;

struct Trinket {
    Obj obj;
    const TrinketOps *ops;
    int x, y, w, h;          /* bounds */
    int z;
    int visible, touchy, movable, stamped;
    int cursor_up, cursor_down;   /* setAOCursor */
    int suppress;            /* bit 0: no script mouse events */
    int in_window;
    Trinket *zprev, *znext;
    Trinket *owner;          /* multi-part owner */
};

extern const ObjClass class_OMTrinket;

/* the game window */
typedef struct {
#ifdef __GNUC__
    u8 fb[SCREEN_W * SCREEN_H] __attribute__((aligned(128)));   /* the PS2 uploads it to the GS straight from here */
#else
    u8 fb[SCREEN_W * SCREEN_H];
#endif
    u8 bg[SCREEN_W * SCREEN_H];
    int have_bg, bg_id;
    u8 pal[768];             /* palette on screen (a movie may override it while it plays) */
    u8 scene_pal[768];       /* palette set by the scene (Scene / palette commands) */
    Trinket *head;           /* lowest z first */
    Trinket *captured, *hover, *focus;
    int last_mx, last_my, mouse_x, mouse_y;
    u32 last_click_time;
    int last_click_x, last_click_y;
    int dblclicks;
    int down_dbl;            /* the mouse-down being handled is the second click of a double click */
    int cursor_id;
    int frozen;              /* FreezeScreen: keep showing the last frame */
    int blackout;            /* StartTransition / GoToBlack .. EndTransition: the screen is black (EffectsWindow
                                finished == 0: effects_Reset painted it black and UpdateFrame presents nothing) */
    int busy;                /* StartTransition .. EndTransition: the hourglass cursor (app_BeginBusyCursor) */
    int min_z;               /* trinkets below this z are neither drawn nor hit (window +0xC8, z_Clamp) */
} Window;

extern Window g_win;

void win_init(void);
void win_clear_trinkets(void);
void trinket_init(Trinket *t, const TrinketOps *ops, int x, int y, int w, int h, int z);
void trinket_attach(Trinket *t);       /* insert into the window list (sorted by z) */
void trinket_detach(Trinket *t);
void trinket_set_z(Trinket *t, int z);
void trinket_set_visible(Trinket *t, int v);
void trinket_move_to(Trinket *t, int x, int y);
void trinket_offset(Trinket *t, int dx, int dy);
void trinket_stamp(Trinket *t);        /* draw into the background and hide */
int  trinket_intersects(Trinket *a, Trinket *b);

/* shared script members of every trinket */
int trinket_set(Obj *o, const char *prop, Msg *m, const char *value);
int trinket_get(Obj *o, const char *prop, Msg *m, char *out, int outsz);
int trinket_play(Obj *o, const char *method, Msg *m);
void trinket_destroy(Obj *o);

void win_set_background(int aseq_id, int pal_id);
void win_set_palette_id(int pal_id);
void win_tick(u32 now);
void win_render(void);
void win_mouse(int ev, int x, int y, u32 now);
Trinket *win_trinket_at(int x, int y);

#endif
