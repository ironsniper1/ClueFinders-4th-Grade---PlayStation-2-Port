/* Sound: WAVE resources mixed in software into one mono 22050 Hz stream (notes\SOUND.md). */
#ifndef CF4_SOUND_H
#define CF4_SOUND_H

#include "common.h"

typedef void (*snd_done_fn)(void *ctx, int handle);

void snd_init(void);
void snd_shutdown(void);
/* Play WAVE resource 'id' from the cached archives. loops: 0 once, -1 forever. volume 0..100.
   Returns a handle (> 0) or 0 if the sound is missing. 'done' runs on the main thread (snd_poll). */
int  snd_play(int id, int loops, int volume, snd_done_fn done, void *ctx);
/* Play raw PCM (s16 mono at 'rate'); the data is copied. */
int  snd_play_pcm(const s16 *pcm, int frames, int rate, int volume, snd_done_fn done, void *ctx);
void snd_stop(int h);
void snd_stop_all(void);
void snd_stop_ctx(void *ctx);     /* stop the sounds started with this done-context */
int  snd_playing(int h);
void snd_set_volume(int h, int volume);
void snd_pause(int h, int paused);
int  snd_duration_ms(int id);
void snd_forget_ctx(void *ctx);   /* drop pending callbacks for an object that is going away */
void snd_poll(void);              /* call once per frame */

/* streaming source (movie audio): append samples; returns frames queued */
int  snd_stream_open(int rate);
void snd_stream_push(int h, const s16 *pcm, int frames);
int  snd_stream_queued(int h);

#endif
