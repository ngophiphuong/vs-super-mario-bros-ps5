/* ps5_audio.c - audio_out.h on the PS5: the APU's samples go into a ring, a thread feeds libSceAudioOut in grains
   of 256 stereo frames (48 kHz). The rate control is upstream's frontend/audio_out.c: the APU's output rate is
   nudged by up to +-1.2 % (plus a learned trim) so the ring stays near its target. */
#include "audio_out.h"
#include "nes.h"
#include "allstars.h"
#include "ps5_app.h"
#include <pthread.h>
#include <stdatomic.h>
#include <string.h>

extern int32_t sceAudioOutInit(void);
extern int32_t sceAudioOutOpen(int32_t user, int32_t type, int32_t index, uint32_t len, uint32_t freq, uint32_t param);
extern int32_t sceAudioOutOutput(int32_t handle, const void *ptr);
extern int32_t sceAudioOutClose(int32_t handle);

#define GRAIN 256
#define RING 16384                       /* mono samples, power of two */

static const struct { int target_ms, max_ms, prime_ms; } presets[3] = {
    { 20, 64, 12 },   /* low */
    { 36, 100, 24 },  /* normal */
    { 70, 180, 50 },  /* safe */
};

static int16_t ring[RING];
static atomic_uint wpos, rpos;
static int handle = -1;
static int base_rate, cur_rate, preset;
static double trim;
static atomic_int running, volume_now = 100;
static pthread_t thread;
static atomic_uint underruns;

static unsigned fill(void) { return atomic_load(&wpos) - atomic_load(&rpos); }

static void *audio_thread(void *arg) {
    (void)arg;
    static int16_t out[GRAIN * 2];
    while (atomic_load(&running)) {
        unsigned have = fill();
        if (have >= GRAIN) {
            unsigned r = atomic_load(&rpos);
            for (int i = 0; i < GRAIN; i++) out[2 * i] = out[2 * i + 1] = ring[(r + i) & (RING - 1)];
            atomic_store(&rpos, r + GRAIN);
        } else {
            memset(out, 0, sizeof out);
            atomic_fetch_add(&underruns, 1);
        }
        sceAudioOutOutput(handle, out);   /* blocks until the device takes the grain (5.33 ms) */
    }
    return NULL;
}

int audio_out_init(int sample_rate, int p) {
    base_rate = cur_rate = sample_rate;
    preset = p < 0 ? 0 : p > 2 ? 2 : p;
    int32_t rc = sceAudioOutInit();
    if (rc < 0 && (uint32_t)rc != 0x80260002u) { app_log("audio: sceAudioOutInit 0x%x", (unsigned)rc); return 0; }
    handle = sceAudioOutOpen(0xFF, 0, 0, GRAIN, 48000, 1 /* S16 stereo */);
    if (handle < 0) { app_log("audio: sceAudioOutOpen 0x%x", (unsigned)handle); handle = -1; return 0; }
    audio_out_clear();
    atomic_store(&running, 1);
    if (pthread_create(&thread, NULL, audio_thread, NULL) != 0) { app_log("audio: thread failed"); return 0; }
    app_log("audio: 48 kHz stereo, grain %d, preset %d", GRAIN, preset);
    return 1;
}

void audio_out_set_preset(int p) { preset = p < 0 ? 0 : p > 2 ? 2 : p; audio_out_clear(); }

void audio_out_clear(void) {
    /* drop what is queued and prime with silence */
    unsigned r = atomic_load(&rpos);
    unsigned n = (unsigned)(base_rate * presets[preset].prime_ms / 1000);
    for (unsigned i = 0; i < n; i++) ring[(r + i) & (RING - 1)] = 0;
    atomic_store(&wpos, r + n);
}

int audio_out_queued_ms(void) { return base_rate ? (int)(fill() * 1000u / (unsigned)base_rate) : 0; }
int audio_out_rate(void) { return cur_rate; }
unsigned audio_out_underruns(void) { return atomic_load(&underruns); }

void audio_out_pump(int muted, int volume) {
    static int16_t buf[4096];
    if (handle >= 0 && !muted) {
        int target = presets[preset].target_ms;
        double err = (double)(target - audio_out_queued_ms()) / target;
        if (err > 1.0) err = 1.0;
        if (err < -1.0) err = -1.0;
        trim += 0.000024 * err;
        if (trim > 0.01) trim = 0.01;
        if (trim < -0.01) trim = -0.01;
        cur_rate = (int)(base_rate * (1.0 + 0.012 * err + trim) + 0.5);
    } else {
        cur_rate = base_rate;
    }
    apu.sample_rate = (uint32_t)cur_rate;
    allstars_music_frame();
    uint32_t n = apu_samples_available();
    unsigned max = (unsigned)(base_rate * presets[preset].max_ms / 1000);
    while (n > 0) {
        uint32_t got = apu_read_samples(buf, n < 4096 ? n : 4096);
        if (!got) break;
        n -= got;
        allstars_music_mix(buf, got, (uint32_t)cur_rate);
        if (muted || handle < 0) continue;
        if (fill() > max) continue;
        unsigned w = atomic_load(&wpos);
        for (uint32_t i = 0; i < got; i++) ring[(w + i) & (RING - 1)] = (int16_t)(buf[i] * volume / 100);
        atomic_store(&wpos, w + got);
    }
}

void audio_out_shutdown(void) {
    if (atomic_load(&running)) {
        atomic_store(&running, 0);
        pthread_join(thread, NULL);
    }
    if (handle >= 0) sceAudioOutClose(handle);
    handle = -1;
}
