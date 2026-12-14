#include "sound.h"
#include "rsc.h"
#include "platform.h"

#define MAX_VOICES 24
#define OUT_RATE 22050

typedef struct {
    int handle;
    s16 *pcm;            /* owned */
    int frames;
    u32 pos;             /* sample index */
    u32 frac;            /* fraction of a sample, 16 bits (a single 16.16 value overflowed after ~3 s) */
    u32 step_fx;         /* 16.16 step per output sample */
    int loops;
    int volume;
    int paused;
    int active;
    int finished;        /* set by the mixer; the callback runs in snd_poll */
    int stream;          /* ring buffer source */
    int ring_cap, ring_r, ring_w;
    snd_done_fn done;
    void *ctx;
} Voice;

static Voice g_voices[MAX_VOICES];
static int g_next_handle = 1;

static void mix_cb(s16 *out, int n) {
    int i, v;
    static int acc[4096];
    while (n > 0) {
        int chunk = n > 4096 ? 4096 : n;
        memset(acc, 0, (size_t)chunk * sizeof(int));
        for (v = 0; v < MAX_VOICES; v++) {
            Voice *s = &g_voices[v];
            if (!s->active || s->paused || s->finished) continue;
            if (s->stream) {
                for (i = 0; i < chunk; i++) {
                    if (s->ring_r == s->ring_w) break;
                    acc[i] += s->pcm[s->ring_r] * s->volume / 100;
                    s->ring_r = (s->ring_r + 1) % s->ring_cap;
                }
                continue;
            }
            for (i = 0; i < chunk; i++) {
                if ((int)s->pos >= s->frames) {
                    if (s->loops != 0) {
                        if (s->loops > 0) s->loops--;
                        s->pos = 0;
                        s->frac = 0;
                    } else { s->finished = 1; break; }
                }
                acc[i] += s->pcm[s->pos] * s->volume / 100;
                s->frac += s->step_fx;
                s->pos += s->frac >> 16;
                s->frac &= 0xFFFF;
            }
        }
        for (i = 0; i < chunk; i++) {
            int x = acc[i];
            out[i] = (s16)(x > 32767 ? 32767 : x < -32768 ? -32768 : x);
        }
        out += chunk;
        n -= chunk;
    }
}

void snd_init(void) {
    memset(g_voices, 0, sizeof g_voices);
    plat_audio_start(mix_cb);
}

void snd_shutdown(void) { snd_stop_all(); }

static Voice *alloc_voice(void) {
    int i;
    for (i = 0; i < MAX_VOICES; i++)
        if (!g_voices[i].active) return &g_voices[i];
    return NULL;
}

/* RIFF WAVE -> s16 mono */
static s16 *wav_decode(const u8 *d, u32 len, int *frames, int *rate) {
    u32 p = 12;
    int ch = 1, bits = 8;
    const u8 *data = NULL;
    u32 dlen = 0;
    s16 *out;
    int i, n;
    *rate = OUT_RATE;
    if (len < 12 || memcmp(d, "RIFF", 4) || memcmp(d + 8, "WAVE", 4)) return NULL;
    while (p + 8 <= len) {
        u32 cl = rd32le(d + p + 4);
        if (!memcmp(d + p, "fmt ", 4) && cl >= 16) {
            ch = rd16le(d + p + 10);
            *rate = (int)rd32le(d + p + 12);
            bits = rd16le(d + p + 22);
        } else if (!memcmp(d + p, "data", 4)) {
            data = d + p + 8;
            dlen = cl;
            if (p + 8 + dlen > len) dlen = len - p - 8;
            break;
        }
        p += 8 + cl + (cl & 1);
    }
    if (!data || ch < 1) return NULL;
    n = (int)(dlen / (u32)(ch * (bits / 8)));
    out = xmalloc((size_t)(n ? n : 1) * sizeof(s16));
    for (i = 0; i < n; i++) {
        int c, acc = 0;
        for (c = 0; c < ch; c++) {
            if (bits == 8) acc += ((int)data[(i * ch + c)] - 128) << 8;
            else acc += (s16)rd16le(data + (i * ch + c) * 2);
        }
        out[i] = (s16)(acc / ch);
    }
    *frames = n;
    return out;
}

int snd_play_pcm(const s16 *pcm, int frames, int rate, int volume, snd_done_fn done, void *ctx) {
    Voice *v;
    int h;
    plat_audio_lock();
    v = alloc_voice();
    if (!v) { plat_audio_unlock(); return 0; }
    memset(v, 0, sizeof *v);
    v->pcm = xmalloc((size_t)(frames ? frames : 1) * sizeof(s16));
    memcpy(v->pcm, pcm, (size_t)frames * sizeof(s16));
    v->frames = frames;
    v->step_fx = (u32)(((u64)rate << 16) / OUT_RATE);
    v->volume = volume;
    v->done = done;
    v->ctx = ctx;
    h = v->handle = g_next_handle++;
    v->active = 1;
    plat_audio_unlock();
    return h;
}

int snd_play(int id, int loops, int volume, snd_done_fn done, void *ctx) {
    u32 len;
    u8 *d = rsc_read(RT_WAVE, id, &len);
    s16 *pcm;
    int frames, rate, h;
    if (!d) { LOGT("WAVE %d not found\n", id); return 0; }
    pcm = wav_decode(d, len, &frames, &rate);
    free(d);
    if (!pcm) return 0;
    h = snd_play_pcm(pcm, frames, rate, volume, done, ctx);
    free(pcm);
    if (h) {
        int i;
        plat_audio_lock();
        for (i = 0; i < MAX_VOICES; i++) if (g_voices[i].handle == h) g_voices[i].loops = loops;
        plat_audio_unlock();
    }
    return h;
}

static Voice *find(int h) {
    int i;
    if (h <= 0) return NULL;
    for (i = 0; i < MAX_VOICES; i++)
        if (g_voices[i].active && g_voices[i].handle == h) return &g_voices[i];
    return NULL;
}

static void free_voice(Voice *v) {
    free(v->pcm);
    v->pcm = NULL;
    v->active = 0;
    v->handle = 0;
}

void snd_stop(int h) {
    Voice *v;
    plat_audio_lock();
    v = find(h);
    if (v) free_voice(v);
    plat_audio_unlock();
}

/* stop every sound started with this callback context (a character's speech when it is interrupted) */
void snd_stop_ctx(void *ctx) {
    int i;
    if (!ctx) return;
    plat_audio_lock();
    for (i = 0; i < MAX_VOICES; i++) if (g_voices[i].active && g_voices[i].ctx == ctx) {
            LOGT("sound %d stopped (interrupted)\n", g_voices[i].handle);
            free_voice(&g_voices[i]);
        }
    plat_audio_unlock();
}

void snd_stop_all(void) {
    int i;
    plat_audio_lock();
    for (i = 0; i < MAX_VOICES; i++) if (g_voices[i].active) free_voice(&g_voices[i]);
    plat_audio_unlock();
}

int snd_playing(int h) {
    Voice *v = find(h);
    return v && !v->finished;
}

void snd_set_volume(int h, int volume) {
    Voice *v = find(h);
    if (v) v->volume = volume < 0 ? 0 : volume > 100 ? 100 : volume;
}

void snd_pause(int h, int paused) {
    Voice *v = find(h);
    if (v) v->paused = paused;
}

int snd_duration_ms(int id) {
    u32 len;
    u8 *d = rsc_read(RT_WAVE, id, &len);
    s16 *pcm;
    int frames = 0, rate = OUT_RATE;
    if (!d) return 0;
    pcm = wav_decode(d, len, &frames, &rate);
    free(d);
    free(pcm);
    return rate ? (int)((u64)frames * 1000 / (u32)rate) : 0;
}

void snd_forget_ctx(void *ctx) {
    int i;
    for (i = 0; i < MAX_VOICES; i++)
        if (g_voices[i].active && g_voices[i].ctx == ctx) { g_voices[i].done = NULL; g_voices[i].ctx = NULL; }
}

void snd_poll(void) {
    int i;
    for (i = 0; i < MAX_VOICES; i++) {
        Voice *v = &g_voices[i];
        if (v->active && v->finished) {
            snd_done_fn fn = v->done;
            void *ctx = v->ctx;
            int h = v->handle;
            plat_audio_lock();
            free_voice(v);
            plat_audio_unlock();
            if (fn) fn(ctx, h);
        }
    }
}

int snd_stream_open(int rate) {
    Voice *v;
    int h;
    (void)rate;
    plat_audio_lock();
    v = alloc_voice();
    if (!v) { plat_audio_unlock(); return 0; }
    memset(v, 0, sizeof *v);
    v->stream = 1;
    v->ring_cap = OUT_RATE * 8;   /* movies front-load some audio */
    v->pcm = xcalloc((size_t)v->ring_cap, sizeof(s16));
    v->volume = 100;
    h = v->handle = g_next_handle++;
    v->active = 1;
    plat_audio_unlock();
    return h;
}

void snd_stream_push(int h, const s16 *pcm, int frames) {
    Voice *v;
    int i;
    plat_audio_lock();
    v = find(h);
    if (v && v->stream)
        for (i = 0; i < frames; i++) {
            int nw = (v->ring_w + 1) % v->ring_cap;
            if (nw == v->ring_r) break;
            v->pcm[v->ring_w] = pcm[i];
            v->ring_w = nw;
        }
    plat_audio_unlock();
}

int snd_stream_queued(int h) {
    Voice *v = find(h);
    if (!v || !v->stream) return 0;
    return (v->ring_w - v->ring_r + v->ring_cap) % v->ring_cap;
}
