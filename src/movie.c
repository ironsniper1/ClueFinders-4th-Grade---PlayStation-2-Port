/* RSmackerMovie: plays a Smacker movie as a trinket (RSmackerMovie::play_start 00476daa, Tick 004774d6,
   play_stop 004770f2). Script: RSmackerMovie file x y [?] [usePalette]; methods start, stop, release,
   addSignals / removeSignals; events finished, signal, mouseDown. */
#include "trinket.h"
#include "smacker.h"
#include "sound.h"
#include "mps.h"
#include "platform.h"

#define MAX_SIGNALS 64

typedef struct {
    Trinket t;
    char file[64];
    Smk *smk;
    int playing;
    int decoded;          /* frames decoded so far */
    u32 start_ms;
    int use_palette;
    int stream;           /* audio stream voice */
    int signals[MAX_SIGNALS], nsignals;
    int last_signal;
    void (*on_done)(void *ctx);   /* C link (MovieAction) */
    void *done_ctx;
    int pal_applied;              /* the movie's palette is on screen */
} Movie;

/* movie_ApplyPaletteToWindow on stop: give the screen back the scene's palette */
static void movie_restore_palette(Movie *mv) {
    if (!mv->pal_applied) return;
    mv->pal_applied = 0;
    memcpy(g_win.pal, g_win.scene_pal, 768);
}

static int movie_sorted_insert(Movie *mv, int f) {
    int i, j;
    for (i = 0; i < mv->nsignals; i++) if (mv->signals[i] == f) return 0;
    if (mv->nsignals >= MAX_SIGNALS) return 0;
    for (i = 0; i < mv->nsignals && mv->signals[i] < f; i++) {}
    for (j = mv->nsignals; j > i; j--) mv->signals[j] = mv->signals[j - 1];
    mv->signals[i] = f;
    mv->nsignals++;
    return 1;
}

/* Movies playing now. While one plays the background music is held (play_resumeBackgroundMusic resumes only
   when there is no current movie) and the game cursor is hidden (RSmackerMovie::play_start). */
int g_movies_playing;
void scene_music_movie_changed(void);

/* While a movie plays the original takes the window's redraw task out of the app's task list
   (play_start 00476daa) and Smacker draws straight to the screen, so the movie covers every trinket;
   movie_Stop then keeps its last frame as the trinket's content at its own z. Here win_render draws the
   playing movies again over everything (movies_draw_over); mouse routing keeps the trinket's own z. */
static void movie_set_playing(Movie *mv, int p) {
    if (mv->playing == p) return;
    mv->playing = p;
    g_movies_playing += p ? 1 : -1;
    if (g_movies_playing < 0) g_movies_playing = 0;
    LOGI("movie %s: %s\n", mv->file, p ? "playing" : "stopped");
    scene_music_movie_changed();
}

static void movie_stop(Movie *mv, int fire) {
    if (!mv->playing) return;
    movie_set_playing(mv, 0);
    movie_restore_palette(mv);
    if (fire) {
        if (mv->on_done) { void (*fn)(void *) = mv->on_done; mv->on_done = NULL; fn(mv->done_ctx); }
        if (!mv->t.obj.dead) obj_fire(&mv->t.obj, "finished");
    }
}

static void movie_tick(Trinket *t, u32 now) {
    Movie *mv = (Movie *)t;
    int due, frames;
    if (!mv->playing || !mv->smk) return;
    frames = smk_frames(mv->smk);
    /* 'now' was read at the top of the main loop and can be older than start_ms (set by the script later in
       the same loop pass): a signed difference, clamped at 0. As unsigned it wrapped to a huge value and the
       whole movie was decoded at once, leaving only its last frame on screen. */
    {
        s32 elapsed = (s32)(now - mv->start_ms);
        if (elapsed < 0) elapsed = 0;
        due = (int)((u64)(u32)elapsed * 1000 / (u32)smk_frame_us(mv->smk)) + 1;
    }
    if (due > frames) due = frames;
    while (mv->decoded < due) {
        int n, i;
        const s16 *a;
        if (!smk_next(mv->smk)) { mv->decoded = frames; break; }
        a = smk_audio(mv->smk, &n);
        if (n > 0 && mv->stream) snd_stream_push(mv->stream, a, n);
        if (mv->use_palette && smk_palette_changed(mv->smk)) { memcpy(g_win.pal, smk_palette(mv->smk), 768); mv->pal_applied = 1; }
        /* signals fire when their frame is reached */
        for (i = 0; i < mv->nsignals; i++)
            if (mv->signals[i] == mv->decoded) { mv->last_signal = mv->decoded; obj_fire(&t->obj, "signal"); if (t->obj.dead) return; }
        mv->decoded++;
    }
    /* the last frame stays up for its full duration, and the sound gets to finish */
    if (mv->decoded >= frames) {
        u32 end = mv->start_ms + (u32)((u64)frames * (u32)smk_frame_us(mv->smk) / 1000);
        s32 past = (s32)(now - end);
        if (past >= 0 && (!mv->stream || snd_stream_queued(mv->stream) == 0 || past >= 1000)) movie_stop(mv, 1);
    }
}

static void movie_draw(Trinket *t, u8 *fb, const ClipRect *clip) {
    Movie *mv = (Movie *)t;
    const u8 *src;
    int w, h, y, x0, x1;
    if (!mv->smk || mv->decoded == 0) return;
    src = smk_pixels(mv->smk);
    w = smk_width(mv->smk);
    h = smk_height(mv->smk);
    x0 = t->x < clip->x0 ? clip->x0 : t->x;
    x1 = t->x + w > clip->x1 ? clip->x1 : t->x + w;
    if (x1 <= x0) return;
    for (y = 0; y < h; y++) {
        int py = t->y + y;
        if (py < clip->y0 || py >= clip->y1) continue;
        memcpy(fb + py * SCREEN_W + x0, src + y * w + (x0 - t->x), (size_t)(x1 - x0));
    }
}

static void movie_destroy(Obj *o) {
    Movie *mv = (Movie *)o;
    trinket_destroy(o);
    movie_set_playing(mv, 0);
    movie_restore_palette(mv);
    if (mv->stream) { snd_stop(mv->stream); mv->stream = 0; }
    if (mv->smk) { smk_close(mv->smk); mv->smk = NULL; }
}

static int movie_play(Obj *o, const char *method, Msg *m) {
    Movie *mv = (Movie *)o;
    if (!strcmp(method, "start")) {
        if (!mv->smk || mv->playing) return 1;
        movie_set_playing(mv, 1);
        mv->start_ms = plat_ticks_ms() - (u32)((u64)mv->decoded * (u32)smk_frame_us(mv->smk) / 1000);
        if (!mv->stream && smk_audio_rate(mv->smk)) mv->stream = snd_stream_open(smk_audio_rate(mv->smk));
        return 1;
    }
    if (!strcmp(method, "stop")) { if (mv->stream) { snd_stop(mv->stream); mv->stream = 0; } movie_stop(mv, 1); return 1; }
    if (!strcmp(method, "release")) {
        if (mv->stream) { snd_stop(mv->stream); mv->stream = 0; }
        movie_stop(mv, 1);
        if (mv->smk) { smk_close(mv->smk); mv->smk = NULL; }
        return 1;
    }
    if (!strcmp(method, "addSignals")) {
        while (msg_remaining(m) > 0) { const char *a = msg_next(m); if (a[0]) movie_sorted_insert(mv, atoi(a)); }
        return 1;
    }
    if (!strcmp(method, "removeSignals")) {
        while (msg_remaining(m) > 0) {
            int f = atoi(msg_next(m)), i, j;
            for (i = 0; i < mv->nsignals; i++)
                if (mv->signals[i] == f) { for (j = i; j < mv->nsignals - 1; j++) mv->signals[j] = mv->signals[j + 1]; mv->nsignals--; break; }
        }
        return 1;
    }
    return 0;
}

static int movie_get(Obj *o, const char *prop, Msg *m, char *out, int outsz) {
    Movie *mv = (Movie *)o;
    (void)m;
    if (!strcmp(prop, "frame")) { out_int(out, outsz, mv->decoded); return 1; }
    if (!strcmp(prop, "frames")) { out_int(out, outsz, mv->smk ? smk_frames(mv->smk) : 0); return 1; }
    if (!strcmp(prop, "width")) { out_int(out, outsz, mv->smk ? smk_width(mv->smk) : 0); return 1; }
    if (!strcmp(prop, "height")) { out_int(out, outsz, mv->smk ? smk_height(mv->smk) : 0); return 1; }
    if (!strcmp(prop, "rate")) { out_int(out, outsz, mv->smk ? 1000000 / smk_frame_us(mv->smk) : 0); return 1; }
    if (!strcmp(prop, "signal")) { out_int(out, outsz, mv->last_signal); return 1; }
    return 0;
}

static const TrinketOps movie_ops = { movie_draw, NULL, movie_tick, NULL, NULL, NULL, NULL, NULL, NULL };

int movie_is_playing(const Trinket *t) { return t->ops == &movie_ops && ((const Movie *)t)->playing; }
static const ObjClass class_RSmackerMovie = { "RSmackerMovie", &class_OMTrinket, movie_destroy, NULL, movie_get, movie_play };

static Movie *movie_new(const char *file, int x, int y, int use_palette) {
    Movie *mv = (Movie *)obj_new(&class_RSmackerMovie, sizeof(Movie));
    FILE *f;
    snprintf(mv->file, sizeof mv->file, "%s", file);
    mv->use_palette = use_palette;
    f = open_data_file("RSC", file);
    mv->smk = f ? smk_open(f) : NULL;
    if (!mv->smk) LOGE("movie %s: cannot open\n", file);
    trinket_init(&mv->t, &movie_ops, x, y, mv->smk ? smk_width(mv->smk) : 0, mv->smk ? smk_height(mv->smk) : 0, 0);
    trinket_attach(&mv->t);
    return mv;
}

static Obj *new_RSmackerMovie(Msg *m) {
    const char *file = msg_next(m);
    int x = msg_next_int(m), y = msg_next_int(m);
    const char *a4 = msg_next(m), *a5 = msg_next(m);
    (void)a4;
    return &movie_new(file, x, y, a5[0] ? atoi(a5) : 1)->t.obj;
}

/* ---------- MovieAction file [maxTime] [usePalette] [autoClose] [interruptible] ---------- */

#include "action.h"
Action *action_new_public(const ActionOps *ops, size_t size, int interruptible);

typedef struct { Action a; char file[64]; int use_palette; Movie *mv; } MovieAct;

static void movieact_done(void *ctx) {
    MovieAct *ma = ctx;
    if (ma->a.obj.dead || !ma->a.active) return;
    if (ma->mv && !ma->mv->t.obj.dead) obj_drop(&ma->mv->t.obj);
    ma->mv = NULL;
    action_finish(&ma->a);
}

static void movieact_start(Action *a) {
    MovieAct *ma = (MovieAct *)a;
    Msg none = { 0, NULL, 0 };
    ma->mv = movie_new(ma->file, 0, 0, ma->use_palette);
    if (!ma->mv->smk) { obj_drop(&ma->mv->t.obj); ma->mv = NULL; action_finish(a); return; }
    trinket_set_z(&ma->mv->t, 0x7FFC);
    ma->mv->on_done = movieact_done;
    ma->mv->done_ctx = ma;
    movie_play(&ma->mv->t.obj, "start", &none);
}

static void movieact_halt(Action *a) {
    MovieAct *ma = (MovieAct *)a;
    if (ma->mv && !ma->mv->t.obj.dead) { ma->mv->on_done = NULL; obj_drop(&ma->mv->t.obj); }
    ma->mv = NULL;
}

static const ActionOps movieact_ops = { movieact_start, movieact_halt, NULL, NULL, movieact_halt };

Action *movie_action_create(Msg *m) {
    const char *file = msg_next(m), *a2 = msg_next(m), *a3 = msg_next(m), *a4 = msg_next(m), *a5 = msg_next(m);
    MovieAct *ma;
    (void)a2; (void)a4;
    if (!file[0]) return NULL;
    ma = (MovieAct *)action_new_public(&movieact_ops, sizeof(MovieAct), a5[0] ? atoi(a5) : 1);
    snprintf(ma->file, sizeof ma->file, "%s", file);
    ma->use_palette = a3[0] ? atoi(a3) : 1;
    return &ma->a;
}

void movie_register(void) { class_register("RSmackerMovie", new_RSmackerMovie); }
