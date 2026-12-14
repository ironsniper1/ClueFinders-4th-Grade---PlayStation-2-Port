/* CF4 engine: a portable reimplementation of the ClueFinders 4th Grade "trinkets" engine.
   It runs the original scripts (.mps) and archives (.RSC) from the disc. */
#ifndef CF4_COMMON_H
#define CF4_COMMON_H

#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _EE
#include <tamtypes.h>   /* the PS2 SDK's own u8..u64/s8..s64 */
#else
typedef uint8_t u8;
typedef int8_t s8;
typedef uint16_t u16;
typedef int16_t s16;
typedef uint32_t u32;
typedef int32_t s32;
typedef uint64_t u64;
#endif

#define SCREEN_W 640
#define SCREEN_H 480

static inline u16 rd16le(const u8 *p) { return (u16)(p[0] | (p[1] << 8)); }
static inline u32 rd32le(const u8 *p) { return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24); }
static inline u16 rd16be(const u8 *p) { return (u16)((p[0] << 8) | p[1]); }
static inline u32 rd32be(const u8 *p) { return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | (u32)p[3]; }

/* logging: level 0 = errors, 1 = info, 2 = trace */
extern int g_log_level;
void log_msg(int level, const char *fmt, ...);
#define LOGE(...) log_msg(0, __VA_ARGS__)
#define LOGI(...) log_msg(1, __VA_ARGS__)
#define LOGT(...) log_msg(2, __VA_ARGS__)

void *xmalloc(size_t n);
void *xcalloc(size_t n, size_t m);
void *xrealloc(void *p, size_t n);
char *xstrdup(const char *s);
int str_ieq(const char *a, const char *b);

/* paths: the disc root holds RSC\ and scripts\ (set by the platform layer) */
extern char g_data_root[512];
FILE *open_data_file(const char *subdir, const char *name);

#endif
