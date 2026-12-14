/* Smacker (SMK2/SMK4) movie decoder: 8-bit video with palette, Huffman-coded audio. */
#ifndef CF4_SMACKER_H
#define CF4_SMACKER_H

#include "common.h"

typedef struct Smk Smk;

Smk *smk_open(FILE *f);              /* takes ownership of f */
void smk_close(Smk *s);
int  smk_width(const Smk *s);
int  smk_height(const Smk *s);
int  smk_frames(const Smk *s);
int  smk_frame_us(const Smk *s);     /* microseconds per frame */
int  smk_audio_rate(const Smk *s);   /* track 0, 0 = none */
/* Decode the next frame. Returns 0 at the end. After it, smk_pixels/smk_palette hold the image and
   smk_audio the track-0 samples of this frame (signed 16-bit mono, *n samples). */
int  smk_next(Smk *s);
const u8 *smk_pixels(const Smk *s);  /* width*height bytes */
const u8 *smk_palette(const Smk *s); /* 256 x rgb */
int  smk_palette_changed(const Smk *s);
const s16 *smk_audio(const Smk *s, int *n);

#endif
