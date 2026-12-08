/* pc_sim.c - runs ps5_main.c on the PC with the PS5 parts replaced: a scripted pad, no sound device, and a
   "display" that keeps the frames asked for (PPM). Checks the game loop: coin, start, play, menu, rewind, states. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nes.h"
#include "ps5_app.h"
#include "ps5_pad.h"
#include "ps5_vk.h"
#include "ps5_ui.h"
#include "ps5_menu.h"

static int frame;
static int last_ctx = -1;
static const char *out_dir = ".";

/* the script: frame ranges and the buttons held */
static const struct { int from, to; uint32_t b; } script[] = {
    { 200, 205, BTN_TRIANGLE },                 /* coin */
    { 260, 265, BTN_OPTIONS },                  /* 1P start */
    { 500, 1400, BTN_RIGHT | BTN_SQUARE },      /* run right */
    { 560, 600, BTN_RIGHT | BTN_SQUARE | BTN_CROSS },
    { 700, 740, BTN_RIGHT | BTN_SQUARE | BTN_CROSS },
    { 840, 880, BTN_RIGHT | BTN_SQUARE | BTN_CROSS },
    { 1000, 1040, BTN_RIGHT | BTN_SQUARE | BTN_CROSS },
    { 1450, 1452, BTN_TOUCHPAD }, { 1453, 1456, BTN_TOUCHPAD | BTN_OPTIONS },   /* menu opens */
    { 1470, 1472, BTN_DOWN }, { 1480, 1482, BTN_DOWN }, { 1490, 1492, BTN_DOWN }, { 1500, 1502, BTN_DOWN },  /* to Lưu trạng thái */
    { 1510, 1512, BTN_CROSS },                  /* save */
    { 1520, 1522, BTN_CIRCLE },                 /* ○: menu closes */
    { 1538, 1539, BTN_TOUCHPAD }, { 1540, 1542, BTN_TOUCHPAD | BTN_OPTIONS },   /* opens again */
    { 1548, 1549, BTN_TOUCHPAD }, { 1550, 1552, BTN_TOUCHPAD | BTN_OPTIONS },   /* Touchpad + Options: closes */
    { 1560, 1680, BTN_L2 },                     /* rewind 2 s */
    { 1700, 1703, BTN_L3 | BTN_R3 },            /* overlay page */
};

int pad_init(void) { return 1; }
uint32_t pad_read(pad_state *st) {
    memset(st, 0, sizeof *st);
    st->lx = st->ly = st->rx = st->ry = 128;
    st->connected = 1;
    for (size_t i = 0; i < sizeof script / sizeof script[0]; i++)
        if (frame >= script[i].from && frame <= script[i].to) st->buttons |= script[i].b;
    return st->buttons;
}
void pad_frame(const uint8_t *r, int context) {
    if (r && frame % 60 == 0) app_log("sim: frame %d $770=%d $0E=%d $75A(lives)=%d $7A0=%d", frame, r[0x770], r[0x0E], r[0x75A], r[0x7A0]);
    if (context != last_ctx) { app_log("sim: frame %d pad context %d (OperMode $770=%d, $0E=%d)", frame, context, r ? r[0x770] : -1, r ? r[0x0E] : -1); last_ctx = context; }
}
void pad_shutdown(void) {}

/* sound: drain the APU */
int audio_out_init(int rate, int preset) { return 1; }
void audio_out_set_preset(int p) {}
void audio_out_clear(void) {}
int audio_out_queued_ms(void) { return 40; }
int audio_out_rate(void) { return 48000; }
unsigned audio_out_underruns(void) { return 0; }
void audio_out_pump(int muted, int volume) { int16_t buf[4096]; while (apu_read_samples(buf, 4096) == 4096) {} }
void audio_out_shutdown(void) {}

/* display */
int vkp_init(int want_h) { return 1; }
void vkp_output(int *w, int *h, double *hz) { *w = 3840; *h = 2160; *hz = 59.94; }
const char *vkp_describe(void) { return "PC sim | 3840x2160 @ 59.94 Hz"; }
void vkp_set_backdrop(const uint8_t *rgba, int w, int h) { app_log("sim: backdrop %dx%d", w, h); }
void vkp_shutdown(void) {}
uint64_t vkp_device_bytes(void) { return 0; }
double vkp_gpu_ms(void) { return 0.3; }
static void save_ppm(const char *name, const uint32_t *px, int w, int h) {
    char p[512];
    snprintf(p, sizeof p, "%s/%s.ppm", out_dir, name);
    FILE *f = fopen(p, "wb");
    fprintf(f, "P6 %d %d 255\n", w, h);
    for (int i = 0; i < w * h; i++) { uint32_t c = px[i]; fputc(c & 0xFF, f); fputc((c >> 8) & 0xFF, f); fputc((c >> 16) & 0xFF, f); }
    fclose(f);
}
int vkp_frame(const uint32_t *game, int gw, int gh, const vkp_params *p, int ui_on) {
    static const int shots[] = { 300, 720, 1460, 1530, 1545, 1555 };
    for (size_t i = 0; i < sizeof shots / sizeof shots[0]; i++)
        if (frame == shots[i]) {
            char n[32];
            snprintf(n, sizeof n, "f%04d", frame);
            save_ppm(n, game, gw, gh);
            if (ui_on) { snprintf(n, sizeof n, "f%04d_ui", frame); 
                char q[512]; snprintf(q, sizeof q, "%s/%s.rgba", out_dir, n); FILE *f = fopen(q, "wb"); fwrite(ui_px, 1, sizeof ui_px, f); fclose(f); }
            app_log("sim: frame %d game %dx%d dst %.0f,%.0f %.0fx%.0f ui %d menu %d aspect %d", frame, gw, gh, p->dst[0], p->dst[1], p->dst[2], p->dst[3], ui_on, menu_is_open(), cfg.aspect);
        }
    return ++frame < 1800;
}
