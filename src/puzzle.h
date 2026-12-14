/* Worksheet puzzles: RPuzzle, RAnswer subclasses, RContainer subclasses (puzzle.c, notes\PUZZLES.md). */
#ifndef CF4_PUZZLE_H
#define CF4_PUZZLE_H

#include "multi.h"
#include "font.h"

#define PZ_MAX 64

typedef struct Container Container;
typedef struct Puzzle Puzzle;

typedef struct Answer {
    Multi m;
    int home_x, home_y, home_z;
    Container *container;      /* +0xf8 */
    int in_dropped_container;  /* its container was dropped while holding it: the original keeps the
                                  stale +0xf8 pointer, so isUsed stays 1 (OWS1 / OWS2 keep solved rows) */
    Puzzle *puzzle;            /* the drop link (+0x110) */
    int dragging;
    char attr[64];
    int value;
    int snap_sound, gohome_sound, pickup_sound;
    int extra_l, extra_t, extra_r, extra_b;
    int graphic_id;
    /* RGraphicTextAnswer */
    char text[64];
    Font *font;
    int text_color, text_dx, text_dy;
    /* RDoubleGraphicTextAnswer: the second box (graphic part 2, text part 4) */
    char text2[64];
    int text2_dx, text2_dy;
    /* RGraphicAnswer */
    int hot_x, hot_y, use_hot;
} Answer;

typedef struct ContainerOps {
    int  (*accepts)(Container *c, Answer *a, int *score);   /* AcceptsAnswer (slot 0x120) */
    void (*add)(Container *c, Answer *a);                   /* AddAnswer (slot 0x10c) */
    void (*removed)(Container *c, Answer *a);
    int  (*full)(Container *c);                             /* IsFull (0x124) */
    int  (*solved)(Container *c);                           /* IsSolved (0x128) */
    /* optional: a dragged answer comes over / leaves / moves over the container (slots 0x114, 0x110 and the
       answer's move link that RFabricContainer installs) */
    void (*flyon)(Container *c, Answer *a);
    void (*flyoff)(Container *c, Answer *a);
    void (*track)(Container *c, Answer *a);
} ContainerOps;

struct Container {
    Multi m;
    const ContainerOps *cops;
    Answer *ans[PZ_MAX];
    int n;
    int enabled, lock, reject, hilited;
    int slide_sound, delta_z;
    int target;                /* value containers */
    /* RAttributeContainer */
    char attr[64];             /* the attribute that solves it (+0x128) */
    int anchor, anchor_x, anchor_y, pixel_compare;
    /* RFabricContainer */
    int seg_count, covered, correct_segs, info_aoid, info_dy;
    /* RStackingContainer */
    int stack_top, solved_count;
    /* RHorizontalContainer: accepted attribute strings (addAnswerMatch) */
    char **matches;
    int nmatches;
};

struct Puzzle {
    Obj obj;
    Answer *ans[PZ_MAX];
    int nans;
    Container *cont[PZ_MAX];
    int ncont;
    int lock, reject, scramble, text_color;
    Container *hilite;
};

extern const ObjClass class_RAnswer, class_RContainer;

void answer_init(Answer *a, int x, int y, int z);
void answer_drop_rect(Answer *a, int *x0, int *y0, int *x1, int *y1);
void answer_move_to(Answer *a, int x, int y);
void answer_return_home(Answer *a);
void answer_leave_container(Answer *a);
void answer_snap_into(Answer *a, int x0, int y0, int x1, int y1);   /* SnapIntoPlace: drop rect centred in the rect */
void container_init(Container *c, const ContainerOps *cops, int x, int y, int w, int h, int z);
void container_put(Container *c, Answer *a);
void puzzle_register(void);

#endif
