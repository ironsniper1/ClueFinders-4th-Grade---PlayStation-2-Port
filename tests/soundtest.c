/* Mixer regression: a 10 s sound must play straight through (the old 16.16 position wrapped after 65536 samples). */
#include "../src/sound.h"
#include "../src/platform.h"

static plat_audio_fn g_fn;
void plat_audio_start(plat_audio_fn fn) { g_fn = fn; }
void plat_audio_lock(void) {}
void plat_audio_unlock(void) {}
void plat_vlog(int level, const char *fmt, va_list ap) { (void)level; vfprintf(stderr, fmt, ap); }
int plat_find_file_ci(const char *s, const char *n, char *o, size_t z) { (void)s; (void)n; (void)o; (void)z; return 0; }
int plat_list_dir(const char *s, void (*fn)(const char *, void *), void *c) { (void)s; (void)fn; (void)c; return 0; }

int main(void) {
    enum { N = 22050 * 10 };
    static s16 pcm[N], out[N];
    int i, bad = 0;
    for (i = 0; i < N; i++) pcm[i] = (s16)(i % 20000);
    snd_init();
    if (!snd_play_pcm(pcm, N, 22050, 100, NULL, NULL)) { printf("FAIL: no voice\n"); return 1; }
    for (i = 0; i < N; i += 1000) g_fn(out + i, (N - i) < 1000 ? N - i : 1000);
    for (i = 0; i < N; i++) if (out[i] != pcm[i]) { if (bad++ < 3) printf("mismatch at %d: %d != %d\n", i, out[i], pcm[i]); }
    printf(bad ? "FAIL: %d samples differ\n" : "PASS: 10 s played straight through\n", bad);
    return bad != 0;
}
