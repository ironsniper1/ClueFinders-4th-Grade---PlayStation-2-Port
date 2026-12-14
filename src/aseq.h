/* ASEQ animations and RRGB palettes (notes\ASEQ_FORMAT.md). */
#ifndef CF4_ASEQ_H
#define CF4_ASEQ_H

#include "common.h"

enum { STEP_END = -1, STEP_LOOP = -2, STEP_PAUSE = -4, STEP_SOUND = -101, STEP_EVENT_MAX = -500 };

typedef struct { s16 x, y, cel, extra; } AseqStep;

typedef struct {
    int regX, regY, flags;   /* registration point (kUseAOCoords position) */
    int nsteps;
    AseqStep *steps;
} AseqSeq;

typedef struct {
    int w, h;
    const u8 *rle;           /* RLE stream; NULL for an empty cel */
    u32 rlelen;
} AseqCel;

typedef struct Aseq {
    int id;
    int refs;
    u8 *data;                /* whole resource */
    u32 len;
    int fps;
    int nseqs, ncels;
    AseqSeq *seqs;
    AseqCel *cels;
    struct Aseq *next;
} Aseq;

/* Load (or share) an ASEQ resource from the cached archives. */
Aseq *aseq_get(int id);
Aseq *aseq_parse(int id, u8 *data, u32 len); /* takes ownership of data */
void aseq_release(Aseq *a);

/* Clip rectangle for drawing: [x0,x1) x [y0,y1). */
typedef struct { int x0, y0, x1, y1; } ClipRect;

/* Draw a cel into an 8-bit surface (pitch = width in bytes). dir: bit0 flip x, bit1 flip y, bit2 transpose. */
extern const u8 *g_cel_remap;   /* set around cel_draw to replace colours */
void cel_draw(u8 *dst, int pitch, int dw, int dh, const AseqCel *c, int x, int y, int dir, const ClipRect *clip);
/* Is the cel pixel at (px,py) (cel-relative, after dir) opaque? */
int cel_hit(const AseqCel *c, int px, int py, int dir);

/* RRGB: 256 x u16 BE {r,g,b}; out = 256 x {r,g,b} bytes */
int rrgb_to_rgb(const u8 *rrgb, u32 len, u8 *out);

#endif
