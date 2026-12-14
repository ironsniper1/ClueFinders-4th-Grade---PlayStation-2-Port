/* smktest <file.smk> <outdir> [frame...] : decodes the whole movie, writes the listed frames as PNG
   (frame numbers are 0-based) and all audio as out.wav; prints timing. */
#include "../src/smacker.h"
#include "../src/png.h"
#include "../src/platform.h"
#include <time.h>

void plat_vlog(int level, const char *fmt, va_list ap) { (void)level; vfprintf(stderr, fmt, ap); }
int plat_find_file_ci(const char *s, const char *n, char *o, size_t z) { (void)s; (void)n; (void)o; (void)z; return 0; }
int plat_list_dir(const char *s, void (*fn)(const char *, void *), void *c) { (void)s; (void)fn; (void)c; return 0; }

static void put32(FILE *f, u32 v) { fputc(v & 255, f); fputc((v >> 8) & 255, f); fputc((v >> 16) & 255, f); fputc(v >> 24, f); }

int main(int argc, char **argv) {
    Smk *s;
    char p[600];
    FILE *wav;
    int fr = 0, i, total = 0;
    clock_t t0;
    if (argc < 3) { fprintf(stderr, "usage: smktest file.smk outdir [frames]\n"); return 1; }
    s = smk_open(fopen(argv[1], "rb"));
    if (!s) { fprintf(stderr, "cannot open\n"); return 1; }
    printf("%dx%d, %d frames, %d us/frame, audio %d Hz\n", smk_width(s), smk_height(s), smk_frames(s), smk_frame_us(s), smk_audio_rate(s));
    snprintf(p, sizeof p, "%s/out.wav", argv[2]);
    wav = fopen(p, "wb");
    fwrite("RIFF\0\0\0\0WAVEfmt ", 1, 16, wav);
    put32(wav, 16); put32(wav, 1 | (1 << 16)); put32(wav, 22050); put32(wav, 44100); put32(wav, 2 | (16 << 16));
    fwrite("data\0\0\0\0", 1, 8, wav);
    t0 = clock();
    while (smk_next(s)) {
        int n;
        const s16 *a = smk_audio(s, &n);
        fwrite(a, 2, (size_t)n, wav);
        total += n;
        for (i = 3; i < argc; i++)
            if (atoi(argv[i]) == fr) {
                snprintf(p, sizeof p, "%s/frame%04d.png", argv[2], fr);
                png_write_indexed(p, smk_pixels(s), smk_width(s), smk_height(s), smk_palette(s));
            }
        fr++;
    }
    printf("decoded %d frames, %d audio samples (%.2f s), in %.2f s\n", fr, total, total / 22050.0, (double)(clock() - t0) / CLOCKS_PER_SEC);
    fseek(wav, 4, SEEK_SET); put32(wav, 36 + total * 2);
    fseek(wav, 40, SEEK_SET); put32(wav, total * 2);
    fclose(wav);
    smk_close(s);
    return 0;
}
