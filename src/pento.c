/* RPentominoGame x y z (RPentominoGame 0043bbca .. 0043f490): CMA's pentomino board.
   The board is cellsH x cellsV cells of cellWidth x cellHeight pixels at (x, y). Its solution layout (rows set
   with setSolutionString, '-' = outside) is drawn as one solutionBoxGraphicID cel per filled cell (DrawContent
   0043ef04; the script stamps it into the background). Twelve pieces (pieceGraphicID n aseq) are animations
   with a 5 x 5 'X' mask for each of 8 views (the table at 004c3a20); the view picks the draw direction
   (table 004c4380). A piece waits centred at the bottom of its home box (setPieceHomeBox, SendPieceHome 0043babc).
   Picking one up lifts it off the board (pento_OnPiecePickedUp 0043c345, 'piecePickedUp'); dropping it snaps it
   to the nearest cell if all its cells are free and on the board, else it goes home (DropPiece 0043c194).
   Dragging a piece over the flipper flips it, over the rotater rotates it, once per visit
   (pento_HandleFlipRotateClick 0043c23b). When the board's filled cells equal the solution, 'solved' fires. */
#include "trinket.h"
#include "anim.h"
#include "mps.h"
#include "sound.h"

#define NPIECES 12

static const char g_shapes[NPIECES][8][26] = {
    { "XX----X---XX-------------", "X-X--XXX-----------------", "XX---X----XX-------------", "XXX--X-X-----------------",
      "XX---X----XX-------------", "X-X--XXX-----------------", "XX----X---XX-------------", "XXX--X-X-----------------" },
    { "-X---XXX---X-------------", "-X---XXX---X-------------", "-X---XXX---X-------------", "-X---XXX---X-------------",
      "-X---XXX---X-------------", "-X---XXX---X-------------", "-X---XXX---X-------------", "-X---XXX---X-------------" },
    { "XX----XX----X------------", "--X---XX--XX-------------", "X----XX----XX------------", "-XX--XX---X--------------",
      "-XX--XX---X--------------", "X----XX----XX------------", "--X---XX--XX-------------", "XX----XX----X------------" },
    { "XX---XXX-----------------", "XX---XX---X--------------", "XXX---XX-----------------", "-X---XX---XX-------------",
      "-XX--XXX-----------------", "XX---XX----X-------------", "XXX--XX------------------", "X----XX---XX-------------" },
    { "-X---XXX--X--------------", "XX----XX---X-------------", "--X--XXX---X-------------", "-X---XX----XX------------",
      "-X---XXX----X------------", "-XX--XX----X-------------", "X----XXX---X-------------", "-X----XX--XX-------------" },
    { "X----XXX--X--------------", "XXX---X----X-------------", "--X--XXX----X------------", "-X----X---XXX------------",
      "--X--XXX----X------------", "XXX---X----X-------------", "X----XXX--X--------------", "-X----X---XXX------------" },
    { "--X----X--XXX------------", "X----X----XXX------------", "XXX--X----X--------------", "XXX----X----X------------",
      "X----X----XXX------------", "--X----X--XXX------------", "XXX----X----X------------", "XXX--X----X--------------" },
    { "XX----X----XX------------", "--X--XXX--X--------------", "XX----X----XX------------", "--X--XXX--X--------------",
      "-XX---X---XX-------------", "X----XXX----X------------", "-XX---X---XX-------------", "X----XXX----X------------" },
    { "XXXX----X----------------", "-X----X----X---XX--------", "X----XXXX----------------", "XX---X----X----X---------",
      "XXXX-X-------------------", "X----X----X----XX--------", "---X-XXXX----------------", "XX----X----X----X--------" },
    { "--XX-XXX-----------------", "X----X----XX----X--------", "-XXX-XX------------------", "X----XX----X----X--------",
      "XX----XXX----------------", "-X----X---XX---X---------", "XXX----XX----------------", "-X---XX---X----X---------" },
    { "X----XX---X----X---------", "XXXX---X-----------------", "-X----X---XX----X--------", "-X---XXXX----------------",
      "-X---XX----X----X--------", "XXXX--X------------------", "X----X----XX---X---------", "--X--XXXX----------------" },
    { "XXXXX--------------------", "X----X----X----X----X----", "XXXXX--------------------", "X----X----X----X----X----",
      "XXXXX--------------------", "X----X----X----X----X----", "XXXXX--------------------", "X----X----X----X----X----" },
};
static const u8 g_view_dir[8] = { 0, 4, 3, 7, 1, 5, 2, 6 };

typedef struct Pento Pento;

typedef struct {
    Anim a;
    Pento *game;
    int index;              /* 0..11 */
    int view;               /* +0x194 */
    int hx0, hy0, hx1, hy1; /* home box +0x198 */
} Piece;

struct Pento {
    Trinket t;
    int cells_h, cells_v, cell_w, cell_h;
    char *board, *solution;
    Piece *piece[NPIECES];
    int home[NPIECES][4];
    Anim *flipper, *rotater, *box;
    int flipper_id, rotater_id, box_id, piece_gfx[NPIECES];
    Piece *latched;         /* +0x1a4: the piece just flipped / rotated */
    int snd_flip, snd_home, snd_pick, snd_rot, snd_snap;
    int cur_grab, cur_spot;
    int pieces_visible;
};

static void psound(int id) { if (id > 0) snd_play(id, 0, 100, NULL, NULL); }

static const char *shape(Piece *p) { return g_shapes[p->index][p->view]; }
static int piece_h(Piece *p) { const char *s = shape(p); int r, c; for (r = 4; r >= 0; r--) for (c = 0; c < 5; c++) if (s[r * 5 + c] == 'X') return r + 1; return 0; }
static int piece_w(Piece *p) { const char *s = shape(p); int r, c; for (c = 4; c >= 0; c--) for (r = 0; r < 5; r++) if (s[r * 5 + c] == 'X') return c + 1; return 0; }

static void piece_set_view(Piece *p, int v) {
    if (v < 0 || v > 7) return;
    p->view = v;
    p->a.draw_dir = g_view_dir[v];
    anim_apply_frame(&p->a, 1);
}

/* SendPieceHome: centred, standing on the bottom of the home box */
static void piece_home(Piece *p) {
    trinket_move_to(&p->a.t, p->hx0 + ((p->hx1 - p->hx0) - p->a.t.w) / 2, p->hy1 - p->a.t.h);
}

/* PixelToCell: to the nearest cell */
static int pix_to_cell(int d, int size) {
    if (size <= 0) return 0;
    return d < 0 ? (d - size / 2 + 1) / size : (d + size / 2) / size;
}

/* PieceToCell: the cell under the piece's top left; 0 when it would stick out of the board */
static int piece_cell(Pento *g, Piece *p, int *cx, int *cy) {
    *cx = pix_to_cell(p->a.t.x - g->t.x, g->cell_w);
    *cy = pix_to_cell(p->a.t.y - g->t.y, g->cell_h);
    return *cx >= 0 && *cx + piece_w(p) - 1 < g->cells_h && *cy >= 0 && *cy + piece_h(p) - 1 < g->cells_v;
}

/* CanPlacePiece: every X of the piece on a free '-' cell */
static int can_place(Pento *g, Piece *p, int cx, int cy) {
    const char *s = shape(p);
    int r, c, w = piece_w(p), h = piece_h(p);
    for (r = 0; r < h; r++)
        for (c = 0; c < w; c++)
            if (s[r * 5 + c] == 'X' && g->board[(cy + r) * g->cells_h + cx + c] != '-') return 0;
    return 1;
}

static void mark(Pento *g, Piece *p, int cx, int cy, char ch) {
    const char *s = shape(p);
    int r, c;
    for (r = 0; r < 5; r++)
        for (c = 0; c < 5; c++)
            if (s[r * 5 + c] == 'X' && cy + r < g->cells_v && cx + c < g->cells_h) g->board[(cy + r) * g->cells_h + cx + c] = ch;
}

/* pentomino_PlacePieceAndCheckSolved */
static void place(Pento *g, Piece *p, int cx, int cy) {
    trinket_move_to(&p->a.t, g->t.x + cx * g->cell_w, g->t.y + cy * g->cell_h);
    mark(g, p, cx, cy, 'X');
    LOGT("pentomino: piece %d at cell %d,%d view %d\n", p->index + 1, cx, cy, p->view);
    if (memcmp(g->board, g->solution, (size_t)(g->cells_h * g->cells_v)) == 0) {
        LOGT("pentomino: solved\n");
        obj_fire(&g->t.obj, "solved");
    }
}

static void lift(Pento *g, Piece *p) {
    int cx, cy;
    if (piece_cell(g, p, &cx, &cy)) mark(g, p, cx, cy, '-');
}

/* ---- piece links ---- */

static void piece_down(Trinket *t, int x, int y) {
    Piece *p = (Piece *)t;
    Pento *g = p->game;
    (void)x; (void)y;
    if (!g || g->t.obj.dead || !t->movable) return;
    lift(g, p);
    psound(g->snd_pick);
    obj_fire(&g->t.obj, "piecePickedUp");
}

static void piece_up(Trinket *t, int x, int y) {
    Piece *p = (Piece *)t;
    Pento *g = p->game;
    int cx, cy;
    (void)x; (void)y;
    if (!g || g->t.obj.dead || !t->movable) return;
    g->latched = NULL;
    if (!piece_cell(g, p, &cx, &cy) || !can_place(g, p, cx, cy)) {
        piece_home(p);
        psound(g->snd_home);
        return;
    }
    psound(g->snd_snap);
    place(g, p, cx, cy);
}

/* pento_HandleFlipRotateClick, the piece's move link */
static void piece_move(Trinket *t, int x, int y) {
    Piece *p = (Piece *)t;
    Pento *g = p->game;
    int on_flip, on_rot;
    (void)x; (void)y;
    if (!g || g->t.obj.dead) return;
    on_flip = g->flipper && !g->flipper->t.obj.dead && trinket_intersects(&g->flipper->t, t);
    on_rot = g->rotater && !g->rotater->t.obj.dead && trinket_intersects(&g->rotater->t, t);
    if (!g->latched && on_flip) {
        g->latched = p;
        piece_set_view(p, (p->view + 4) & 7);
        LOGT("pentomino: piece %d flipped to view %d\n", p->index + 1, p->view);
        psound(g->snd_flip);
    } else if (!g->latched && on_rot) {
        int v = p->view;
        if (v < 4) v = (v + 1) & 3; else v = v - 1 == 3 ? 7 : v - 1;
        g->latched = p;
        piece_set_view(p, v);
        LOGT("pentomino: piece %d rotated to view %d\n", p->index + 1, p->view);
        psound(g->snd_rot);
    } else if (g->latched && !on_flip && !on_rot) g->latched = NULL;
}

static const TrinketOps piece_ops = { anim_draw, anim_hit, anim_tick, piece_down, piece_up, piece_move, NULL, NULL, NULL };
static const ObjClass class_PentominoPiece = { "PentominoPiece", &class_OMAnimation, NULL, NULL, NULL, NULL };

/* ---- the board ---- */

static void pento_draw(Trinket *t, u8 *fb, const ClipRect *clip) {
    Pento *g = (Pento *)t;
    int cx, cy;
    if (!g->box || !g->box->cel || !g->solution) return;
    for (cx = 0; cx < g->cells_h; cx++)
        for (cy = 0; cy < g->cells_v; cy++)
            if (g->solution[cy * g->cells_h + cx] != '-')
                cel_draw(fb, SCREEN_W, SCREEN_W, SCREEN_H, g->box->cel, t->x + cx * g->cell_w, t->y + cy * g->cell_h, 0, clip);
}

static int pento_hit(Trinket *t, int x, int y) { (void)t; (void)x; (void)y; return 0; }

static const TrinketOps pento_ops = { pento_draw, pento_hit, NULL, NULL, NULL, NULL, NULL, NULL, NULL };

static void pento_bounds(Pento *g) {
    g->t.w = g->cells_h * g->cell_w;
    g->t.h = g->cells_v * g->cell_h;
}

static void pento_alloc(Pento *g) {
    size_t n = (size_t)(g->cells_h * g->cells_v);
    free(g->board); free(g->solution);
    g->board = xmalloc(n); g->solution = xmalloc(n);
    memset(g->board, '-', n); memset(g->solution, '-', n);
}

static void drop_anim(Anim **a) { if (*a && !(*a)->t.obj.dead) obj_drop(&(*a)->t.obj); *a = NULL; }

static Anim *pento_button(Pento *g, int id) {
    Anim *a = anim_create(&class_OMAnimation, sizeof(Anim), id, USE_AO_COORDS, USE_AO_COORDS);
    if (!a) return NULL;
    trinket_set_z(&a->t, g->t.z);
    a->t.movable = 0;
    a->t.touchy = 0;
    return a;
}

static void pento_destroy(Obj *o) {
    Pento *g = (Pento *)o;
    int i;
    for (i = 0; i < NPIECES; i++) if (g->piece[i]) { g->piece[i]->game = NULL; if (!g->piece[i]->a.t.obj.dead) obj_drop(&g->piece[i]->a.t.obj); g->piece[i] = NULL; }
    drop_anim(&g->flipper); drop_anim(&g->rotater); drop_anim(&g->box);
    free(g->board); free(g->solution);
    g->board = g->solution = NULL;
    trinket_destroy(o);
}

static Piece *arg_piece(Pento *g, Msg *m) {
    int n = msg_next_int(m) - 1;
    return (n >= 0 && n < NPIECES) ? g->piece[n] : NULL;
}

static void piece_cursors(Pento *g, Piece *p) {
    p->a.t.cursor_up = g->cur_spot > 0 ? g->cur_spot : 0;
    p->a.t.cursor_down = g->cur_grab > 0 ? g->cur_grab : 0;
}

static int pento_set(Obj *o, const char *prop, Msg *m, const char *value) {
    Pento *g = (Pento *)o;
    int v = atoi(value), i;
    if (!strcmp(prop, "cellsH") || !strcmp(prop, "cellsV")) {
        int *f = prop[5] == 'H' ? &g->cells_h : &g->cells_v;
        if (v && v != *f) { *f = v; pento_alloc(g); pento_bounds(g); }
        return 1;
    }
    if (!strcmp(prop, "cellWidth")) { g->cell_w = v; pento_bounds(g); return 1; }
    if (!strcmp(prop, "cellHeight")) { g->cell_h = v; pento_bounds(g); return 1; }
    if (!strcmp(prop, "pieceGraphicID")) {
        int n = msg_next_int(m) - 1;
        Piece *p;
        if (n < 0 || n >= NPIECES) return 1;
        if (g->piece[n]) { g->piece[n]->game = NULL; if (!g->piece[n]->a.t.obj.dead) obj_drop(&g->piece[n]->a.t.obj); g->piece[n] = NULL; }
        p = (Piece *)anim_create(&class_PentominoPiece, sizeof(Piece), v, USE_AO_COORDS, USE_AO_COORDS);
        if (!p) return 1;
        g->piece_gfx[n] = v;
        p->a.t.ops = &piece_ops;
        p->a.t.movable = 1;
        p->game = g;
        p->index = n;
        p->hx0 = p->hy0 = 0; p->hx1 = p->hy1 = -1;
        trinket_set_z(&p->a.t, g->t.z + 1);
        piece_cursors(g, p);
        trinket_set_visible(&p->a.t, g->pieces_visible);
        g->piece[n] = p;
        return 1;
    }
    if (!strcmp(prop, "pieceView")) {
        Piece *p = arg_piece(g, m);
        int cx, cy, on;
        if (!p) return 1;
        on = piece_cell(g, p, &cx, &cy);
        if (on) mark(g, p, cx, cy, '-');
        piece_set_view(p, v);
        if (on && can_place(g, p, cx, cy)) place(g, p, cx, cy);
        else piece_home(p);
        return 1;
    }
    if (!strcmp(prop, "pieceIsAnchored")) { Piece *p = arg_piece(g, m); if (p) p->a.t.movable = !v; return 1; }
    if (!strcmp(prop, "piecesVisible")) {
        g->pieces_visible = v;
        for (i = 0; i < NPIECES; i++) if (g->piece[i]) trinket_set_visible(&g->piece[i]->a.t, v);
        return 1;
    }
    if (!strcmp(prop, "flipperGraphicID")) { drop_anim(&g->flipper); g->flipper_id = v; g->flipper = pento_button(g, v); return 1; }
    if (!strcmp(prop, "rotaterGraphicID")) { drop_anim(&g->rotater); g->rotater_id = v; g->rotater = pento_button(g, v); return 1; }
    if (!strcmp(prop, "solutionBoxGraphicID")) {
        drop_anim(&g->box);
        g->box_id = v;
        g->box = anim_create(&class_OMAnimation, sizeof(Anim), v, USE_AO_COORDS, USE_AO_COORDS);
        if (g->box) { trinket_set_visible(&g->box->t, 0); g->box->t.touchy = 0; }
        return 1;
    }
    if (!strcmp(prop, "pieceFlippedSoundID")) { g->snd_flip = v; return 1; }
    if (!strcmp(prop, "pieceGoHomeSoundID")) { g->snd_home = v; return 1; }
    if (!strcmp(prop, "piecePickedUpSoundID")) { g->snd_pick = v; return 1; }
    if (!strcmp(prop, "pieceRotatedSoundID")) { g->snd_rot = v; return 1; }
    if (!strcmp(prop, "pieceSnappedSoundID")) { g->snd_snap = v; return 1; }
    if (!strcmp(prop, "pieceGrabAOCursorID") || !strcmp(prop, "pieceSpotAOCursorID")) {
        if (prop[5] == 'G') g->cur_grab = v; else g->cur_spot = v;
        for (i = 0; i < NPIECES; i++) if (g->piece[i]) piece_cursors(g, g->piece[i]);
        return 1;
    }
    return 0;
}

static int pento_get(Obj *o, const char *prop, Msg *m, char *out, int outsz) {
    Pento *g = (Pento *)o;
    if (!strcmp(prop, "pieceCellX") || !strcmp(prop, "pieceCellY")) {
        Piece *p = arg_piece(g, m);
        int cx, cy;
        if (!p || !piece_cell(g, p, &cx, &cy)) { out_str(out, outsz, ""); return 1; }
        out_int(out, outsz, prop[9] == 'X' ? cx : cy);
        return 1;
    }
    if (!strcmp(prop, "pieceView")) { Piece *p = arg_piece(g, m); out_int(out, outsz, p ? p->view : 0); return 1; }
    if (!strcmp(prop, "pieceIsAnchored")) { Piece *p = arg_piece(g, m); out_int(out, outsz, p ? !p->a.t.movable : 0); return 1; }
    if (!strcmp(prop, "pieceGraphicID")) { int n = msg_next_int(m) - 1; out_int(out, outsz, (n >= 0 && n < NPIECES) ? g->piece_gfx[n] : 0); return 1; }
    if (!strcmp(prop, "cellsH")) { out_int(out, outsz, g->cells_h); return 1; }
    if (!strcmp(prop, "cellsV")) { out_int(out, outsz, g->cells_v); return 1; }
    if (!strcmp(prop, "cellWidth")) { out_int(out, outsz, g->cell_w); return 1; }
    if (!strcmp(prop, "cellHeight")) { out_int(out, outsz, g->cell_h); return 1; }
    if (!strcmp(prop, "piecesVisible")) { out_int(out, outsz, g->pieces_visible); return 1; }
    if (!strcmp(prop, "flipperGraphicID")) { out_int(out, outsz, g->flipper_id); return 1; }
    if (!strcmp(prop, "rotaterGraphicID")) { out_int(out, outsz, g->rotater_id); return 1; }
    if (!strcmp(prop, "solutionBoxGraphicID")) { out_int(out, outsz, g->box_id); return 1; }
    if (!strcmp(prop, "pieceFlippedSoundID")) { out_int(out, outsz, g->snd_flip); return 1; }
    if (!strcmp(prop, "pieceGoHomeSoundID")) { out_int(out, outsz, g->snd_home); return 1; }
    if (!strcmp(prop, "piecePickedUpSoundID")) { out_int(out, outsz, g->snd_pick); return 1; }
    if (!strcmp(prop, "pieceRotatedSoundID")) { out_int(out, outsz, g->snd_rot); return 1; }
    if (!strcmp(prop, "pieceSnappedSoundID")) { out_int(out, outsz, g->snd_snap); return 1; }
    if (!strcmp(prop, "pieceGrabAOCursorID")) { out_int(out, outsz, g->cur_grab); return 1; }
    if (!strcmp(prop, "pieceSpotAOCursorID")) { out_int(out, outsz, g->cur_spot); return 1; }
    return 0;
}

static int pento_play(Obj *o, const char *method, Msg *m) {
    Pento *g = (Pento *)o;
    int i;
    if (!strcmp(method, "setSolutionString")) {
        int row = msg_next_int(m) - 1;
        const char *s = msg_next(m);
        size_t len = strlen(s);
        if (row >= 0 && row < g->cells_v && (int)len <= g->cells_h) memcpy(g->solution + row * g->cells_h, s, len);
        return 1;
    }
    if (!strcmp(method, "setPieceHomeBox")) {
        int n = msg_next_int(m) - 1, x0 = msg_next_int(m), y0 = msg_next_int(m), x1 = msg_next_int(m), y1 = msg_next_int(m);
        if (n < 0 || n >= NPIECES) return 1;
        g->home[n][0] = x0; g->home[n][1] = y0; g->home[n][2] = x1; g->home[n][3] = y1;
        if (g->piece[n]) {
            Piece *p = g->piece[n];
            p->hx0 = x0; p->hy0 = y0; p->hx1 = x1; p->hy1 = y1;
            piece_home(p);
        }
        return 1;
    }
    if (!strcmp(method, "setPieceCellXY")) {
        Piece *p = arg_piece(g, m);
        int x = msg_next_int(m), y = msg_next_int(m), cx, cy;
        if (!p || x < 0 || y < 0 || x + piece_w(p) - 1 >= g->cells_h || y + piece_h(p) - 1 >= g->cells_v) return 1;
        if (piece_cell(g, p, &cx, &cy)) mark(g, p, cx, cy, '-');
        if (can_place(g, p, x, y)) place(g, p, x, y);
        else piece_home(p);
        return 1;
    }
    if (!strcmp(method, "reset")) {
        int cx, cy;
        for (i = 0; i < NPIECES; i++) {
            Piece *p = g->piece[i];
            if (p && p->a.t.movable && piece_cell(g, p, &cx, &cy)) { mark(g, p, cx, cy, '-'); piece_home(p); }
        }
        return 1;
    }
    return trinket_play(o, method, m);
}

static const ObjClass class_RPentominoGame = { "RPentominoGame", &class_OMTrinket, pento_destroy, pento_set, pento_get, pento_play };

static Obj *new_RPentominoGame(Msg *m) {
    int x = msg_next_int(m), y = msg_next_int(m), z = msg_next_int(m);
    Pento *g = (Pento *)obj_new(&class_RPentominoGame, sizeof(Pento));
    trinket_init(&g->t, &pento_ops, x, y, 0, 0, z);
    g->t.movable = 0;
    g->t.touchy = 0;
    g->cells_h = g->cells_v = 20;
    pento_alloc(g);
    g->snd_flip = g->snd_home = g->snd_pick = g->snd_rot = g->snd_snap = -1;
    g->cur_grab = g->cur_spot = -1;
    g->pieces_visible = 1;
    trinket_attach(&g->t);
    return &g->t.obj;
}

void pento_register(void) {
    class_register("RPentominoGame", new_RPentominoGame);
}
