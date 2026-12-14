/* rendertest <disc root> <archive> <aseq id> <rrgb id> <out.png> : draws cel 0 of every sequence's first step */
#include "../src/common.h"
#include "../src/rsc.h"
#include "../src/aseq.h"
#include "../src/png.h"
#include "../src/platform.h"

void plat_vlog(int level, const char *fmt, va_list ap) { (void)level; vfprintf(stderr, fmt, ap); }
int plat_find_file_ci(const char *s, const char *n, char *o, size_t z) { (void)s; (void)n; (void)o; (void)z; return 0; }
int plat_list_dir(const char *s, void (*fn)(const char *, void *), void *c) { (void)s; (void)fn; (void)c; return 0; }

int main(int argc, char **argv) {
    static u8 fb[SCREEN_W * SCREEN_H], pal[768];
    Aseq *a;
    u8 *rr;
    u32 len;
    int i;
    if (argc < 6) { fprintf(stderr, "usage\n"); return 1; }
    snprintf(g_data_root, sizeof g_data_root, "%s", argv[1]);
    rsc_init();
    if (!rsc_load_archive(argv[2], 0)) return 1;
    a = aseq_get(atoi(argv[3]));
    rr = rsc_read(RT_RRGB, atoi(argv[4]), &len);
    if (!a || !rr) { fprintf(stderr, "missing aseq or palette\n"); return 1; }
    rrgb_to_rgb(rr, len, pal);
    memset(fb, 255, sizeof fb);
    printf("aseq %d: %d seqs %d cels fps %d\n", a->id, a->nseqs, a->ncels, a->fps);
    for (i = 0; i < a->nseqs; i++) {
        AseqSeq *s = &a->seqs[i];
        int j;
        printf(" seq %d reg (%d,%d) steps %d\n", i, s->regX, s->regY, s->nsteps);
        for (j = 0; j < s->nsteps; j++)
            if (s->steps[j].cel >= 0) {
                AseqCel *c = &a->cels[s->steps[j].cel];
                cel_draw(fb, SCREEN_W, SCREEN_W, SCREEN_H, c, s->regX + s->steps[j].x, s->regY + s->steps[j].y, 0, NULL);
                printf("  cel %d %dx%d at %d,%d\n", s->steps[j].cel, c->w, c->h, s->regX + s->steps[j].x, s->regY + s->steps[j].y);
                break;
            }
    }
    png_write_indexed(argv[5], fb, SCREEN_W, SCREEN_H, pal);
    return 0;
}
