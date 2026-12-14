#include "rsc.h"
#include "platform.h"
#include <ctype.h>

/* Every .RSC in the RSC folder is registered at startup (rsc_ScanDirectory), so resources are found
   in any archive. CacheDLL marks an archive as cached: cached archives are searched first (most recent
   first) and keep their file open. */
static RscArchive *g_archives;
static int g_cache_seq;

static int cmp_entry(const void *a, const void *b) {
    const RscEntry *x = a, *y = b;
    return (int)x->id - (int)y->id;
}

static int read_at(FILE *f, u32 off, void *buf, u32 n) {
    if (fseek(f, (long)off, SEEK_SET) != 0) return 0;
    return fread(buf, 1, n, f) == n;
}

static RscArchive *rsc_parse(FILE *f, const char *name) {
    u8 hdr[0x40], neh[0x40];
    u32 ne, rt, fsize;
    u8 *tab;
    u32 tablen;
    int shift, pos, i;
    RscArchive *a;

    fseek(f, 0, SEEK_END);
    fsize = (u32)ftell(f);
    if (!read_at(f, 0, hdr, sizeof hdr) || hdr[0] != 'M' || hdr[1] != 'Z') { LOGE("%s: not MZ\n", name); return NULL; }
    ne = rd32le(hdr + 0x3C);
    if (!read_at(f, ne, neh, sizeof neh) || neh[0] != 'N' || neh[1] != 'E') { LOGE("%s: not NE\n", name); return NULL; }
    rt = ne + rd16le(neh + 0x24);
    tablen = ne + rd16le(neh + 0x26) - rt;
    if (tablen < 4 || rt + tablen > fsize) tablen = fsize - rt < 0x10000 ? fsize - rt : 0x10000;
    tab = xmalloc(tablen + 16);
    memset(tab, 0, tablen + 16);
    if (!read_at(f, rt, tab, tablen)) { free(tab); return NULL; }

    a = xcalloc(1, sizeof *a);
    a->file = f;
    snprintf(a->name, sizeof a->name, "%s", name);
    for (i = 0; a->name[i]; i++) a->name[i] = (char)tolower((unsigned char)a->name[i]);

    shift = rd16le(tab);
    pos = 2;
    while ((u32)pos + 8 <= tablen && rd16le(tab + pos) != 0) {
        int cnt = rd16le(tab + pos + 2);
        a->ntypes++;
        pos += 8 + cnt * 12;
    }
    a->types = xcalloc((size_t)(a->ntypes ? a->ntypes : 1), sizeof(RscType));
    pos = 2;
    for (i = 0; i < a->ntypes; i++) {
        RscType *t = &a->types[i];
        u16 tid = rd16le(tab + pos);
        int cnt = rd16le(tab + pos + 2), j;
        t->ordinal = tid;
        if (tid & 0x8000) snprintf(t->name, sizeof t->name, "#%u", tid & 0x7FFF);
        else { int l = tab[tid]; if (l > 7) l = 7; memcpy(t->name, tab + tid + 1, (size_t)l); t->name[l] = 0; }
        t->count = cnt;
        t->entries = xcalloc((size_t)(cnt ? cnt : 1), sizeof(RscEntry));
        pos += 8;
        for (j = 0; j < cnt; j++) {
            RscEntry *e = &t->entries[j];
            e->offset = (u32)rd16le(tab + pos) << shift;
            e->length = (u32)rd16le(tab + pos + 2) << shift;
            e->id = rd16le(tab + pos + 6) & 0x7FFF;
            if (e->offset + e->length > fsize) e->length = e->offset < fsize ? fsize - e->offset : 0;
            pos += 12;
        }
        qsort(t->entries, (size_t)cnt, sizeof(RscEntry), cmp_entry);
    }
    free(tab);

    /* NAMETABLE (type 15) names the numeric types: {u16 size, u16 typeOrd, u16 idOrd, typeName\0, idName\0} */
    for (i = 0; i < a->ntypes; i++) {
        if (a->types[i].ordinal == 0x800F && a->types[i].count > 0) {
            RscEntry *e = &a->types[i].entries[0];
            u8 *nt = rsc_read_entry(a, e);
            u32 p = 0;
            if (!nt) break;
            while (p + 7 <= e->length) {
                u16 sz = rd16le(nt + p), ord = rd16le(nt + p + 2);
                const char *tn = (const char *)nt + p + 6;
                int k;
                if (sz < 7) break;
                for (k = 0; k < a->ntypes; k++) {
                    RscType *t = &a->types[k];
                    if ((t->ordinal & 0x8000) && (t->ordinal & 0x7FFF) == (ord & 0x7FFF) && t->name[0] == '#' && *tn) {
                        size_t l = strnlen(tn, sz - 6);
                        if (l > 7) l = 7;
                        memcpy(t->name, tn, l);
                        t->name[l] = 0;
                    }
                }
                p += sz;
            }
            free(nt);
            break;
        }
    }
    return a;
}

RscArchive *rsc_open_file(const char *path) {
    FILE *f = fopen(path, "rb");
    const char *base;
    RscArchive *a;
    if (!f) return NULL;
    base = strrchr(path, '/');
    if (!base) base = strrchr(path, '\\');
    base = base ? base + 1 : path;
    a = rsc_parse(f, base);
    if (!a) fclose(f);
    return a;
}

void rsc_close_file(RscArchive *a) {
    int i;
    if (!a) return;
    for (i = 0; i < a->ntypes; i++) free(a->types[i].entries);
    free(a->types);
    if (a->file) fclose(a->file);
    free(a);
}

static FILE *archive_reopen(RscArchive *a) {
    if (!a->file) {
        a->file = open_data_file("RSC", a->name);
        if (!a->file) a->file = open_data_file("INSTALL", a->name);
    }
    return a->file;
}

u8 *rsc_read_entry(RscArchive *a, const RscEntry *e) {
    u8 *buf;
    int temp = a->file == NULL;
    if (!archive_reopen(a)) return NULL;
    buf = xmalloc(e->length + 1);
    if (!read_at(a->file, e->offset, buf, e->length)) { free(buf); buf = NULL; }
    else buf[e->length] = 0;
    if (temp && !a->refs) { fclose(a->file); a->file = NULL; }
    return buf;
}

static void register_cb(const char *name, void *ctx) {
    size_t n = strlen(name);
    FILE *f;
    RscArchive *a;
    (void)ctx;
    if (n < 5 || !str_ieq(name + n - 4, ".rsc")) return;
    f = open_data_file("RSC", name);
    if (!f) return;
    a = rsc_parse(f, name);
    if (!a) { fclose(f); return; }
    fclose(a->file);
    a->file = NULL;
    a->next = g_archives;
    g_archives = a;
}

void rsc_init(void) {
    int n;
    g_archives = NULL;
    n = plat_list_dir("RSC", register_cb, NULL);
    LOGI("registered %d files in RSC\n", n);
}

void rsc_shutdown(void) {
    RscArchive *a = g_archives, *n;
    while (a) { n = a->next; rsc_close_file(a); a = n; }
    g_archives = NULL;
}

RscArchive *rsc_find_archive(const char *name) {
    RscArchive *a;
    for (a = g_archives; a; a = a->next)
        if (str_ieq(a->name, name)) return a;
    return NULL;
}

RscArchive *rsc_load_archive(const char *name, int keep) {
    RscArchive *a = rsc_find_archive(name);
    if (!a) {
        FILE *f = open_data_file("RSC", name);
        if (!f) f = open_data_file("INSTALL", name);
        if (!f) { LOGE("CacheDLL: archive %s not found\n", name); return NULL; }
        a = rsc_parse(f, name);
        if (!a) { fclose(f); return NULL; }
        a->next = g_archives;
        g_archives = a;
    }
    if (!a->refs) LOGI("archive %s cached\n", a->name);
    a->refs = 1;
    a->cache_seq = ++g_cache_seq;
    if (keep) a->keep = 1;
    archive_reopen(a);
    return a;
}

static void uncache(RscArchive *a) {
    a->refs = 0;
    a->cache_seq = 0;
    if (a->file) { fclose(a->file); a->file = NULL; }
}

void rsc_unload_archive(const char *name) {
    RscArchive *a = rsc_find_archive(name);
    if (a && a->refs) uncache(a);
}

void rsc_unload_all(int force) {
    RscArchive *a;
    for (a = g_archives; a; a = a->next)
        if (a->refs && (force || !a->keep)) uncache(a);
}

static const RscEntry *find_in(RscArchive *a, const char *type, int id) {
    int i;
    for (i = 0; i < a->ntypes; i++) {
        RscType *t = &a->types[i];
        if (strcmp(t->name, type) == 0) {
            int lo = 0, hi = t->count - 1;
            while (lo <= hi) {
                int mid = (lo + hi) / 2;
                if (t->entries[mid].id == id) return &t->entries[mid];
                if (t->entries[mid].id < id) lo = mid + 1; else hi = mid - 1;
            }
            return NULL;
        }
    }
    return NULL;
}

int rsc_find(const char *type, int id, RscArchive **arc, const RscEntry **ent) {
    RscArchive *a, *best = NULL;
    const RscEntry *be = NULL;
    /* cached archives first, most recently cached first */
    for (a = g_archives; a; a = a->next) {
        if (a->refs && (!best || a->cache_seq > best->cache_seq)) {
            const RscEntry *e = find_in(a, type, id);
            if (e) { best = a; be = e; }
        }
    }
    if (!best) {
        for (a = g_archives; a; a = a->next) {
            const RscEntry *e = find_in(a, type, id);
            if (e) { best = a; be = e; LOGT("%s %d found in uncached %s\n", type, id, a->name); break; }
        }
    }
    if (!best) return 0;
    if (arc) *arc = best;
    if (ent) *ent = be;
    return 1;
}

int rsc_has(const char *type, int id) { return rsc_find(type, id, NULL, NULL); }

u8 *rsc_read(const char *type, int id, u32 *len) {
    RscArchive *a;
    const RscEntry *e;
    if (!rsc_find(type, id, &a, &e)) return NULL;
    if (len) *len = e->length;
    return rsc_read_entry(a, e);
}
