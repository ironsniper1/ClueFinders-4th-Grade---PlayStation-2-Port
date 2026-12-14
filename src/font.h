/* NFNT bitmap fonts from font.rsc (notes\NFNT_FORMAT.md). TrueType and system font requests are
   mapped onto the NFNT faces, since the console builds have no GDI. */
#ifndef CF4_FONT_H
#define CF4_FONT_H

#include "common.h"
#include "aseq.h"

typedef struct Font {
    int id;
    int first, last, kern_max, rect_w, rect_h, ascent, descent, leading, row_bytes;
    u8 *data;
    const u8 *strike;
    u16 *loc;    /* last-first+3 entries */
    u16 *ow;     /* offset<<8 | advance, 0xFFFF missing */
    int refs;
    struct Font *next;
} Font;

Font *font_get(int id);                  /* NFNT by id (loads from the cached archives) */
Font *font_default(void);                /* stand-in for the Windows system font */
Font *font_for_truetype(const char *name, int size, int style);
int  font_text_width(Font *f, const char *s);
int  font_char_width(Font *f, unsigned char c);
/* draw with the baseline at y */
void font_draw(Font *f, u8 *fb, int pitch, int x, int y, const char *s, u8 color, const ClipRect *clip);

#endif
