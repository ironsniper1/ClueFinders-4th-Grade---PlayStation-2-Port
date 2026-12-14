#include "common.h"
#include <stdarg.h>
#include <ctype.h>
#include "platform.h"

int g_log_level = 1;
char g_data_root[512] = ".";

void log_msg(int level, const char *fmt, ...) {
    va_list ap;
    if (level > g_log_level) return;
    va_start(ap, fmt);
    plat_vlog(level, fmt, ap);
    va_end(ap);
}

void *xmalloc(size_t n) {
    void *p = malloc(n ? n : 1);
    if (!p) { LOGE("out of memory (%u bytes)\n", (unsigned)n); abort(); }
    return p;
}
void *xcalloc(size_t n, size_t m) {
    void *p = calloc(n ? n : 1, m ? m : 1);
    if (!p) { LOGE("out of memory\n"); abort(); }
    return p;
}
void *xrealloc(void *p, size_t n) {
    p = realloc(p, n ? n : 1);
    if (!p) { LOGE("out of memory\n"); abort(); }
    return p;
}
char *xstrdup(const char *s) {
    size_t n = strlen(s) + 1;
    char *d = xmalloc(n);
    memcpy(d, s, n);
    return d;
}
int str_ieq(const char *a, const char *b) {
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
        a++; b++;
    }
    return *a == *b;
}

/* The disc is case-insensitive (CD-ROM / FAT); the host file system may not be. Try the name as given,
   then lower case, then upper case, then a directory scan through the platform layer. */
FILE *open_data_file(const char *subdir, const char *name) {
    char path[1024], alt[256];
    FILE *f;
    size_t i, n = strlen(name);
    if (n >= sizeof alt) return NULL;
    snprintf(path, sizeof path, "%s/%s/%s", g_data_root, subdir, name);
    if ((f = fopen(path, "rb"))) return f;
    for (i = 0; i <= n; i++) alt[i] = (char)tolower((unsigned char)name[i]);
    snprintf(path, sizeof path, "%s/%s/%s", g_data_root, subdir, alt);
    if ((f = fopen(path, "rb"))) return f;
    for (i = 0; i <= n; i++) alt[i] = (char)toupper((unsigned char)name[i]);
    snprintf(path, sizeof path, "%s/%s/%s", g_data_root, subdir, alt);
    if ((f = fopen(path, "rb"))) return f;
    if (plat_find_file_ci(subdir, name, path, sizeof path)) return fopen(path, "rb");
    return NULL;
}
