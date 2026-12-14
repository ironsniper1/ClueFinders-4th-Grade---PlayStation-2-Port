#ifndef CF4_PNG_H
#define CF4_PNG_H
#include "common.h"
int png_write_rgb(const char *path, const u8 *rgb, int w, int h);
int png_write_indexed(const char *path, const u8 *pix, int w, int h, const u8 *pal);
#endif
