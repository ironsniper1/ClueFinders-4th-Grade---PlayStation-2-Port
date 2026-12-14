/* .RSC archives: Win16 NE resource-only DLLs used as resource containers (notes\RESOURCES.md). */
#ifndef CF4_RSC_H
#define CF4_RSC_H

#include "common.h"

/* resource type tags */
#define RT_ASEQ "ASEQ"
#define RT_WAVE "WAVE"
#define RT_RRGB "RRGB"
#define RT_NFNT "NFNT"

typedef struct {
    u32 offset, length;
    u16 id;
} RscEntry;

typedef struct {
    char name[8];      /* "ASEQ", "WAVE", ... (or "#nnnn" for unnamed numeric types) */
    u16 ordinal;       /* NE type id (0x8000 | n) */
    int count;
    RscEntry *entries; /* sorted by id */
} RscType;

typedef struct RscArchive {
    char name[32];     /* lower-case file name, e.g. "signin.rsc" */
    FILE *file;
    int ntypes;
    RscType *types;
    int keep;          /* CacheDLL keep flag: survives UncacheAllDLLs */
    int refs;          /* 1 while cached */
    int cache_seq;     /* order of caching: higher = searched first */
    struct RscArchive *next;
} RscArchive;

void rsc_init(void);
void rsc_shutdown(void);

/* CacheDLL / UncacheDLL / UncacheAllDLLs. Names are matched case-insensitively. */
RscArchive *rsc_load_archive(const char *name, int keep);
void rsc_unload_archive(const char *name);
void rsc_unload_all(int force);
RscArchive *rsc_find_archive(const char *name);

/* Find a resource by type and id in every loaded archive (most recently loaded first). */
int rsc_find(const char *type, int id, RscArchive **arc, const RscEntry **ent);
/* Read a resource into a new buffer (caller frees). Returns NULL if missing. */
u8 *rsc_read(const char *type, int id, u32 *len);
int rsc_has(const char *type, int id);

/* Open an archive file directly (no cache list), for tools. */
RscArchive *rsc_open_file(const char *path);
void rsc_close_file(RscArchive *a);
u8 *rsc_read_entry(RscArchive *a, const RscEntry *e);

#endif
