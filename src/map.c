/* RMap z (RMap 004373cc .. 00439b42) and MapAction (00411aa4): OWS3's desert map.
   A multi-trinket: the map picture (mapGraphicID, part 1, dz 0), the start and finish marks (parts 2 and 3,
   dz 1) and a trail of direction arrows (parts 100..199 or 200..299, dz 1). The map is cellsH x cellsV cells of
   cellSizeH x cellSizeV pixels from the picture's top left; a part is centred in its cell (map_PlaceAtPart
   00437b59). Each row's terrain is a string of digits (setTerrain row "0010..."): 0 = open ground, 1..9 = a trap.
   'addMove dir n' queues n steps in a direction (0 N, 1 S, 2 E, 3 W, 4 NE, 5 NW, 6 SE, 7 SW). 'move' walks them
   from the start, one cell every moveDelay ticks (1/60 s), drawing the direction's arrow on each cell
   (StepOneCell 00437647). Leaving the map plays offMapSoundID, a trap plays its trapSoundID; both stop the walk.
   The walk also ends after the last move (no arrow on the finish cell). Then 'finished' fires.
   A new walk shows the previous trail with frame 2 and removes the one before it. */
#include "multi.h"
#include "anim.h"
#include "action.h"
#include "mps.h"
#include "sound.h"
#include "platform.h"

#define MAP_MAX_MOVES 64

typedef struct Map Map;
typedef struct MapAct MapAct;

struct Map {
    Multi m;
    int cells_h, cells_v, cell_w, cell_h;
    char *terrain;
    int dir_gfx[8];
    int trap_snd[10];
    int map_gfx, start_gfx, finish_gfx, offmap_snd;
    int start_x, start_y, finish_x, finish_y;
    int move_dir[MAP_MAX_MOVES], move_n[MAP_MAX_MOVES], nmoves;
    int moving, cur_move, left;      /* +0xf0, the move iterator +0x144, cells left in it +0x108 */
    int cx, cy;                       /* +0x148 */
    int trail_base, trail_next;       /* +0x10c, +0x110 */
    int move_delay;                   /* +0x114, in 1/60 s */
    u32 next_time;                    /* +0x118 */
    int paused;
    u32 pause_time;
    MapAct *action;                   /* the MapAction waiting for 'finished' (+0x120) */
};

struct MapAct { Action a; char var[64]; Map *map; };

static u32 ticks_ms(int ticks) { return (u32)(ticks * 1000 / 60); }

static void map_snd(int id) { if (id > 0) snd_play(id, 0, 100, NULL, NULL); }

/* map_PlaceAtPart: centred in cell (x, y) of the map picture */
static void map_place(Map *mp, Trinket *part, int x, int y) {
    Trinket *pic = multi_find_trinket(&mp->m, 1);
    int px = pic ? pic->x : 0, py = pic ? pic->y : 0;
    trinket_move_to(part, px + x * mp->cell_w + (mp->cell_w - part->w) / 2,
                          py + y * mp->cell_h + (mp->cell_h - part->h) / 2);
}

static void map_place_marks(Map *mp) {
    Trinket *t = multi_find_trinket(&mp->m, 2);
    if (t) map_place(mp, t, mp->start_x, mp->start_y);
    t = multi_find_trinket(&mp->m, 3);
    if (t) map_place(mp, t, mp->finish_x, mp->finish_y);
}

/* map_CreateAnimPart (aseq, dz, id): an OMAnimation at its AO coordinates, added as a part */
static Trinket *map_part(Map *mp, int aseq, int dz, int id) {
    Anim *a;
    if (aseq == -1) return NULL;
    a = anim_create(&class_OMAnimation, sizeof(Anim), aseq, USE_AO_COORDS, USE_AO_COORDS);
    if (!a) return NULL;
    a->t.touchy = 0;
    multi_add_part(&mp->m, &a->t, dz, id, 1);
    return &a->t;
}

static void map_stop(Map *mp) { mp->moving = 0; mp->paused = 0; }

static void mapact_finished(MapAct *ma);

/* map_FireFinished: the script event, then the MapAction's link */
static void map_fire_finished(Map *mp) {
    MapAct *ma = mp->action;
    LOGT("map: finished at cell %d,%d (finish %d,%d)\n", mp->cx, mp->cy, mp->finish_x, mp->finish_y);
    obj_fire(&mp->m.t.obj, "finished");   /* a dropped object stays allocated (obj_drop only marks it) */
    if (!mp->m.t.obj.dead && ma && mp->action == ma) mapact_finished(ma);
}

static void map_arrow(Map *mp, int dir) {
    Trinket *t = map_part(mp, mp->dir_gfx[dir], 1, mp->trail_next++);
    if (t) map_place(mp, t, mp->cx, mp->cy);
}

/* StepOneCell: returns 0 when the walk is over */
static int map_step(Map *mp, int fire) {
    int dir = mp->move_dir[mp->cur_move], c;
    static const int dx[8] = { 0, 0, 1, -1, 1, -1, 1, -1 }, dy[8] = { -1, 1, 0, 0, -1, -1, 1, 1 };
    if (dir >= 0 && dir < 8) { mp->cx += dx[dir]; mp->cy += dy[dir]; }
    if (mp->cx < 0 || mp->cx >= mp->cells_h || mp->cy < 0 || mp->cy >= mp->cells_v) {
        LOGT("map: off the map at %d,%d\n", mp->cx, mp->cy);
        map_snd(mp->offmap_snd);
        map_stop(mp);
        if (fire) map_fire_finished(mp);
        return 0;
    }
    c = mp->terrain ? (signed char)(mp->terrain[mp->cy * mp->cells_h + mp->cx] - '0') : 0;
    if (c != 0) {
        LOGT("map: trap %d at %d,%d\n", c, mp->cx, mp->cy);
        if (c > 0 && c < 10) map_snd(mp->trap_snd[c]);
        map_stop(mp);
        if (fire) map_fire_finished(mp);
        return 0;
    }
    if (dir < 0 || dir > 7) dir = 0;
    if (--mp->left == 0) {
        if (++mp->cur_move >= mp->nmoves) {
            map_stop(mp);
            if (mp->cx != mp->finish_x || mp->cy != mp->finish_y) map_arrow(mp, dir);
            if (fire) map_fire_finished(mp);
            return 0;
        }
        map_arrow(mp, dir);
        mp->left = mp->move_n[mp->cur_move];
        return 1;
    }
    map_arrow(mp, dir);
    return 1;
}

/* play_move */
static void map_move(Map *mp) {
    int id;
    if (mp->nmoves < 1) { map_fire_finished(mp); return; }
    map_stop(mp);
    mp->cx = mp->start_x;
    mp->cy = mp->start_y;
    for (id = mp->trail_base; id < mp->trail_base + 100; id++) {
        Anim *a = (Anim *)multi_find_trinket(&mp->m, id);
        if (a) { a->state = AS_PAUSED; anim_set_frame(a, 2); }
    }
    mp->trail_base = 300 - mp->trail_base;
    for (id = mp->trail_base; id < mp->trail_base + 100; id++) multi_remove_id(&mp->m, id);
    mp->trail_next = mp->trail_base;
    mp->cur_move = 0;
    mp->left = mp->move_n[0];
    mp->next_time = plat_ticks_ms();
    mp->moving = 1;
    LOGT("map: move from %d,%d, %d moves\n", mp->cx, mp->cy, mp->nmoves);
}

/* play_interruptMove: the rest of the walk at once, without 'finished' */
static void map_interrupt(Map *mp) {
    while (mp->moving) if (!map_step(mp, 0)) break;
}

/* OnMoveTimer */
static void map_tick(Trinket *t, u32 now) {
    Map *mp = (Map *)t;
    multi_tick(t, now);
    if (t->obj.dead || !mp->moving || mp->paused) return;
    if ((int)(now - mp->next_time) > 0) {
        mp->next_time += ticks_ms(mp->move_delay);
        map_step(mp, 1);
    }
}

static const TrinketOps map_ops = { NULL, multi_hit, map_tick, NULL, NULL, NULL, multi_on_offset, multi_on_visible, multi_on_z };

static void map_alloc_terrain(Map *mp) {
    free(mp->terrain);
    mp->terrain = NULL;
    if (mp->cells_h > 0 && mp->cells_v > 0) {
        mp->terrain = malloc((size_t)(mp->cells_h * mp->cells_v));
        if (mp->terrain) memset(mp->terrain, '0', (size_t)(mp->cells_h * mp->cells_v));
    }
}

static void map_destroy(Obj *o) {
    Map *mp = (Map *)o;
    if (mp->action) { mp->action->map = NULL; mp->action = NULL; }
    free(mp->terrain);
    mp->terrain = NULL;
    multi_destroy(o);
}

static int map_set(Obj *o, const char *prop, Msg *m, const char *value) {
    Map *mp = (Map *)o;
    int v = atoi(value);
    if (!strcmp(prop, "cellsH")) { if (v != mp->cells_h) { mp->cells_h = v; map_alloc_terrain(mp); } return 1; }
    if (!strcmp(prop, "cellsV")) { if (v != mp->cells_v) { mp->cells_v = v; map_alloc_terrain(mp); } return 1; }
    if (!strcmp(prop, "cellSizeH")) { mp->cell_w = v; map_place_marks(mp); return 1; }
    if (!strcmp(prop, "cellSizeV")) { mp->cell_h = v; map_place_marks(mp); return 1; }
    if (!strcmp(prop, "directionGraphicID")) { int i = msg_next_int(m); if (i >= 0 && i < 8) mp->dir_gfx[i] = v; return 1; }
    if (!strcmp(prop, "trapSoundID")) { int i = msg_next_int(m); if (i >= 0 && i < 10) mp->trap_snd[i] = v; return 1; }
    if (!strcmp(prop, "offMapSoundID")) { mp->offmap_snd = v; return 1; }
    if (!strcmp(prop, "moveDelay")) { mp->move_delay = v; return 1; }
    if (!strcmp(prop, "mapGraphicID")) {
        if (v != mp->map_gfx) {
            mp->map_gfx = v;
            multi_remove_id(&mp->m, 1);
            map_part(mp, v, 0, 1);
            map_place_marks(mp);
            multi_recalc_bounds(&mp->m);
        }
        return 1;
    }
    if (!strcmp(prop, "startGraphicID") || !strcmp(prop, "finishGraphicID")) {
        int start = prop[0] == 's', id = start ? 2 : 3;
        int *g = start ? &mp->start_gfx : &mp->finish_gfx;
        if (v != *g) {
            Trinket *t;
            *g = v;
            multi_remove_id(&mp->m, id);
            t = map_part(mp, v, 1, id);
            if (t) map_place(mp, t, start ? mp->start_x : mp->finish_x, start ? mp->start_y : mp->finish_y);
        }
        return 1;
    }
    if (!strcmp(prop, "startX")) { mp->start_x = v; map_place_marks(mp); return 1; }
    if (!strcmp(prop, "startY")) { mp->start_y = v; map_place_marks(mp); return 1; }
    if (!strcmp(prop, "finishX")) { mp->finish_x = v; map_place_marks(mp); return 1; }
    if (!strcmp(prop, "finishY")) { mp->finish_y = v; map_place_marks(mp); return 1; }
    return 0;
}

static int map_get(Obj *o, const char *prop, Msg *m, char *out, int outsz) {
    Map *mp = (Map *)o;
    if (!strcmp(prop, "cellsH")) { out_int(out, outsz, mp->cells_h); return 1; }
    if (!strcmp(prop, "cellsV")) { out_int(out, outsz, mp->cells_v); return 1; }
    if (!strcmp(prop, "cellSizeH")) { out_int(out, outsz, mp->cell_w); return 1; }
    if (!strcmp(prop, "cellSizeV")) { out_int(out, outsz, mp->cell_h); return 1; }
    if (!strcmp(prop, "directionGraphicID")) { int i = msg_next_int(m); out_int(out, outsz, (i >= 0 && i < 8) ? mp->dir_gfx[i] : -1); return 1; }
    if (!strcmp(prop, "trapSoundID")) { int i = msg_next_int(m); out_int(out, outsz, (i >= 0 && i < 10) ? mp->trap_snd[i] : -1); return 1; }
    if (!strcmp(prop, "offMapSoundID")) { out_int(out, outsz, mp->offmap_snd); return 1; }
    if (!strcmp(prop, "moveDelay")) { out_int(out, outsz, mp->move_delay); return 1; }
    if (!strcmp(prop, "mapGraphicID")) { out_int(out, outsz, mp->map_gfx); return 1; }
    if (!strcmp(prop, "startGraphicID")) { out_int(out, outsz, mp->start_gfx); return 1; }
    if (!strcmp(prop, "finishGraphicID")) { out_int(out, outsz, mp->finish_gfx); return 1; }
    if (!strcmp(prop, "startX")) { out_int(out, outsz, mp->start_x); return 1; }
    if (!strcmp(prop, "startY")) { out_int(out, outsz, mp->start_y); return 1; }
    if (!strcmp(prop, "finishX")) { out_int(out, outsz, mp->finish_x); return 1; }
    if (!strcmp(prop, "finishY")) { out_int(out, outsz, mp->finish_y); return 1; }
    return 0;
}

static int map_play(Obj *o, const char *method, Msg *m) {
    Map *mp = (Map *)o;
    if (!strcmp(method, "addMove")) {
        int dir = msg_next_int(m), n = msg_next_int(m);
        if (mp->nmoves < MAP_MAX_MOVES) { mp->move_dir[mp->nmoves] = dir; mp->move_n[mp->nmoves] = n; mp->nmoves++; }
        return 1;
    }
    if (!strcmp(method, "clearMoves")) { map_stop(mp); mp->nmoves = 0; return 1; }
    if (!strcmp(method, "move")) { map_move(mp); return 1; }
    if (!strcmp(method, "interruptMove")) { map_interrupt(mp); return 1; }
    if (!strcmp(method, "pause")) { if (mp->moving && !mp->paused) { mp->paused = 1; mp->pause_time = plat_ticks_ms(); } return 1; }
    if (!strcmp(method, "resume")) { if (mp->moving && mp->paused) { mp->paused = 0; mp->next_time += plat_ticks_ms() - mp->pause_time; } return 1; }
    if (!strcmp(method, "setTerrain")) {
        int row = msg_next_int(m) - 1;
        const char *s = msg_next(m);
        if (mp->terrain && row >= 0 && row < mp->cells_v && (int)strlen(s) <= mp->cells_h)
            strncpy(mp->terrain + row * mp->cells_h, s, (size_t)mp->cells_h);
        return 1;
    }
    return multi_play(o, method, m);
}

static const ObjClass class_RMap = { "RMap", &class_OMMultiTrinket, map_destroy, map_set, map_get, map_play };

static Obj *new_RMap(Msg *m) {
    int z = msg_next_int(m), i;
    Map *mp = (Map *)obj_new(&class_RMap, sizeof(Map));
    multi_init(&mp->m, &map_ops, z);
    trinket_attach(&mp->m.t);
    for (i = 0; i < 8; i++) mp->dir_gfx[i] = -1;
    for (i = 0; i < 10; i++) mp->trap_snd[i] = -1;
    mp->map_gfx = mp->start_gfx = mp->finish_gfx = mp->offmap_snd = -1;
    mp->trail_base = 200;
    mp->move_delay = 60;
    return &mp->m.t.obj;
}

/* ---- MapAction map [flag]: starts the walk and finishes on 'finished'; halting it ends the walk at once ---- */

Action *action_new_public(const ActionOps *ops, size_t size, int interruptible);

static void mapact_finished(MapAct *ma) {
    if (ma->map) { ma->map->action = NULL; ma->map = NULL; }
    if (ma->a.active) action_finish(&ma->a);
}

static void mapact_start(Action *a) {
    MapAct *ma = (MapAct *)a;
    Obj *o = mps_lookup_object(ma->var);
    if (!o || !obj_is_a(o, &class_RMap)) { LOGI("MapAction: no map %s\n", ma->var); action_finish(a); return; }
    ma->map = (Map *)o;
    ma->map->action = ma;
    map_move(ma->map);
}

static void mapact_halt(Action *a) {
    MapAct *ma = (MapAct *)a;
    Map *mp = ma->map;
    if (!mp) return;
    mp->action = NULL;
    ma->map = NULL;
    if (!mp->m.t.obj.dead) map_interrupt(mp);
}

static void mapact_release(Action *a) {
    MapAct *ma = (MapAct *)a;
    if (ma->map) { ma->map->action = NULL; ma->map = NULL; }
}

static const ActionOps mapact_ops = { mapact_start, mapact_halt, NULL, NULL, mapact_release };

Action *map_action_create(Msg *m) {
    const char *var = msg_next(m), *flag = msg_next(m);
    MapAct *ma;
    if (!var[0]) return NULL;
    ma = (MapAct *)action_new_public(&mapact_ops, sizeof(MapAct), flag[0] ? atoi(flag) : 1);
    snprintf(ma->var, sizeof ma->var, "%s", var);
    return &ma->a;
}

void map_register(void) {
    class_register("RMap", new_RMap);
}
