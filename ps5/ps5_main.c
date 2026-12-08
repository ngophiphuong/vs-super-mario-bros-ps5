/* ps5_main.c - VS. Super Mario Bros. on the PS5: the recompiled game (runtime/, generated/) driven by a PS5 frontend.
   Picture: ps5_vk.c, sound: ps5_audio.c, DualSense: ps5_pad.c, menu: ps5_menu.c, FPS / RAM overlay: ps5_perf.c.
   Everything the game writes lives in DATA_DIR (/data/gameswitch2/<title id>), never in /app0. */
#include <errno.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "nes.h"
#include "palette.h"
#include "widescreen.h"
#include "rewind.h"
#include "audio_out.h"
#include "ps5_app.h"
#include "ps5_menu.h"
#include "ps5_pad.h"
#include "ps5_perf.h"
#include "ps5_ui.h"
#include "ps5_vk.h"
#if VSSMB_PS5
#include <ps5platform/klog.h>
extern int32_t sceSystemServiceHideSplashScreen(void);
#endif

#define FB_W 256
#define FB_H 240
#define OVERSCAN 8
#define SAMPLE_RATE 48000
#define COIN_FRAMES 4
#define REDO_WINDOW 90

unsigned audio_out_underruns(void);

app_config cfg;
static const app_config cfg_defaults = {
    .aspect = 2, .scaling = 0,   /* 16:9: the level drawn beside the picture, not stretched */ .filter = 2, .shader = 0, .shader_strength = 1, .colors = 0, .overscan = 0,
    .no_sprite_limit = 0, .walk_to_edge = 1, .backdrop = 1, .output_res = 0,
    .volume = 80, .audio_latency = 1,
    .layout = 0, .swap_confirm = 0, .rumble = 2, .triggers = 2, .rewind = 1, .runahead = 1,
    .coinage = 1, .lives = 0, .bonus = 0, .fast_timer = 0, .continue_lives = 0,
    .state_slot = 1,
#if VSSMB_TEST_BUILD
    .perf_overlay = PERF_FPS,   /* rule 14: the test build opens with the FPS page */
#else
    .perf_overlay = PERF_HIDDEN,
#endif
};

static FILE *log_file;
static int running = 1, menu_open_, rom_ok;
static char rom_error[200];
static uint32_t palette_abgr[512];
static uint32_t frame_rgba[WS_W * WS_H];
static uint8_t wide_fb[WS_W * WS_H], wide_emph[WS_H];
static int frame_w = FB_W, frame_h = FB_H;
static int out_w = 1920, out_h = 1080;
static void *rw_state, *ra_state;
static size_t st_size;
static int redo_hold, coin_timer, coin_was_down;
static char toast_text[200];
static double toast_until;
static uint8_t *backdrop;
static int game_frames;

/* ---------------------------------------------------------------- basics */
static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

void app_log(const char *fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    fprintf(stderr, "%s\n", buf);
    if (log_file) { fprintf(log_file, "%.3f %s\n", now_ms() / 1000.0, buf); fflush(log_file); }
}

void app_toast(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(toast_text, sizeof toast_text, fmt, ap);
    va_end(ap);
    toast_until = now_ms() + 2500;
}

static void make_dir(const char *p) {
    if (mkdir(p, 0777) != 0 && errno != EEXIST) fprintf(stderr, "mkdir %s: %d\n", p, errno);
    chmod(p, 0777);   /* FTP can write into it (a folder the game made otherwise answers 550) */
}

static int file_exists(const char *p) {
    struct stat st;
    return stat(p, &st) == 0;
}

/* tmp -> path, over an existing file (rename does not replace on every system) */
static int replace_file(const char *tmp, const char *path) {
    if (rename(tmp, path) == 0) return 0;
    remove(path);
    return rename(tmp, path);
}

/* ---------------------------------------------------------------- settings (vssmb.ini) */
#define INI_PATH DATA_DIR "/vssmb.ini"
/* the settings' version: a file from an older build gets the new defaults that changed since */
#define INI_VERSION 2   /* 2: 16:9 by default */
static int ini_version;
static const struct { const char *key; int *v; int lo, hi; } ini_keys[] = {
    { "ini_version", &ini_version, 0, 1000 },
    { "aspect", &cfg.aspect, 0, 2 }, { "scaling", &cfg.scaling, 0, 2 }, { "filter", &cfg.filter, 0, 2 },
    { "shader", &cfg.shader, 0, 3 }, { "shader_strength", &cfg.shader_strength, 0, 2 }, { "colors", &cfg.colors, 0, 1 },
    { "overscan", &cfg.overscan, 0, 1 }, { "no_sprite_limit", &cfg.no_sprite_limit, 0, 1 },
    { "walk_to_edge", &cfg.walk_to_edge, 0, 1 }, { "backdrop", &cfg.backdrop, 0, 1 }, { "output_res", &cfg.output_res, 0, 3 },
    { "volume", &cfg.volume, 0, 100 }, { "audio_latency", &cfg.audio_latency, 0, 2 },
    { "layout", &cfg.layout, 0, 1 }, { "swap_confirm", &cfg.swap_confirm, 0, 1 }, { "rumble", &cfg.rumble, 0, 3 },
    { "triggers", &cfg.triggers, 0, 3 }, { "rewind", &cfg.rewind, 0, 1 }, { "runahead", &cfg.runahead, 0, 2 },
    { "coinage", &cfg.coinage, 0, 7 }, { "lives", &cfg.lives, 0, 1 }, { "bonus", &cfg.bonus, 0, 3 },
    { "fast_timer", &cfg.fast_timer, 0, 1 }, { "continue_lives", &cfg.continue_lives, 0, 1 },
    { "state_slot", &cfg.state_slot, 1, 9 }, { "perf_overlay", &cfg.perf_overlay, 0, 3 },
};
#define N_INI ((int)(sizeof ini_keys / sizeof ini_keys[0]))

static void config_load(void) {
    cfg = cfg_defaults;
    ini_version = INI_VERSION;
    FILE *f = fopen(INI_PATH, "r");
    if (!f) { app_log("settings: none yet, defaults"); return; }
    ini_version = 0;   /* a file without the key is from the first builds */
    char line[256];
    while (fgets(line, sizeof line, f)) {
        char *eq = strchr(line, '=');
        if (!eq || line[0] == '#' || line[0] == ';') continue;
        *eq = 0;
        char *k = line, *v = eq + 1;
        while (*k == ' ') k++;
        for (char *e = k + strlen(k); e > k && (e[-1] == ' ' || e[-1] == '\t'); ) *--e = 0;
        for (int i = 0; i < N_INI; i++)
            if (strcmp(k, ini_keys[i].key) == 0) {
                int x = atoi(v);
                if (x >= ini_keys[i].lo && x <= ini_keys[i].hi) *ini_keys[i].v = x;
            }
    }
    fclose(f);
    app_log("settings: read %s (version %d)", INI_PATH, ini_version);
    if (ini_version < 2) { cfg.aspect = 2; app_log("settings: older file, aspect set to 16:9"); }
    ini_version = INI_VERSION;
}

void config_save(void) {
    char tmp[256];
    snprintf(tmp, sizeof tmp, "%s.tmp", INI_PATH);
    FILE *f = fopen(tmp, "w");
    if (!f) { app_log("settings: cannot write %s (%d)", tmp, errno); return; }
    fprintf(f, "# VS. Super Mario Bros. (PS5) - settings, written by the game's Tuỳ chọn menu\n");
    for (int i = 0; i < N_INI; i++) fprintf(f, "%s=%d\n", ini_keys[i].key, *ini_keys[i].v);
    fclose(f);
    replace_file(tmp, INI_PATH);
}

/* NAME=VALUE lines of vssmb_env.txt in the data folder become environment variables (A/B tests without a rebuild) */
static void load_env_file(void) {
    FILE *f = fopen(DATA_DIR "/vssmb_env.txt", "r");
    if (!f) return;
    char line[512];
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        char *eq = strchr(line, '=');
        if (!eq || line[0] == '#') continue;
        *eq = 0;
        setenv(line, eq + 1, 1);
        app_log("env: %s=%s", line, eq + 1);
    }
    fclose(f);
}

/* ---------------------------------------------------------------- the cabinet */
static uint8_t dip_bits(void) {   /* the Thùng máy tab as the board's DIP switches (see frontend/sdl_main.c) */
    int c = cfg.coinage == 0 ? 7 : cfg.coinage - 1;
    uint8_t d = (uint8_t)(((c >> 2) & 1) | ((c >> 1) & 1) << 1 | (c & 1) << 2);
    if (cfg.lives) d |= 0x08;
    if (cfg.bonus & 2) d |= 0x10;
    if (cfg.bonus & 1) d |= 0x20;
    if (cfg.fast_timer) d |= 0x40;
    if (cfg.continue_lives) d |= 0x80;
    return d;
}

static void build_palette(void) {
    uint32_t argb[512];
    if (cfg.colors == 1) nes_palette_build_vs_composite(argb, cart.vs_ppu);
    else nes_palette_build_rgb(argb, cart.vs_ppu);
    for (int i = 0; i < 512; i++) {   /* the texture is R8G8B8A8: bytes R, G, B, A */
        uint32_t c = argb[i];
        palette_abgr[i] = 0xFF000000u | (c & 0xFF) << 16 | (c & 0xFF00) | ((c >> 16) & 0xFF);
    }
}

static void power_on(void) {
    sys.vs_dip = dip_bits();
    nes_power();
    rewind_clear();
    apu_flush_samples();
    audio_out_clear();
    redo_hold = 0;
}

/* the pad as the cabinet's buttons. pad bits: A 1, B 2, coin 4, start 8, up 0x10, down 0x20, left 0x40, right 0x80 */
static void vs_input(uint8_t pad, int start2) {
    int coin_down = (pad & 0x04) != 0;
    if (coin_down && !coin_was_down && coin_timer == 0) coin_timer = COIN_FRAMES;
    coin_was_down = coin_down;
    uint8_t coin = 0;
    if (coin_timer > 0) { coin = 1; coin_timer--; }
    uint8_t play = (uint8_t)(pad & 0xF3);
    int luigi = cart.vs && ram[0x077A] == 1 && ram[0x0753] == 1;   /* Luigi's turn reads the right pad */
    uint8_t left = luigi ? 0 : play, right = luigi ? play : 0;
    if (pad & 0x08) left |= 0x04;     /* 1P start */
    if (start2) right |= 0x04;        /* 2P start */
    nes_set_pad(0, left);
    nes_set_pad(1, right);
    nes_set_vs_coin(coin);
}

/* ---------------------------------------------------------------- the picture's geometry (as frontend/sdl_main.c) */
typedef struct { int x, y, w, h; } rect;
static int widescreen_on(void) { return cfg.aspect >= 2; }
static double target_aspect(int src_h) {
    return cfg.aspect == 1 ? 4.0 / 3.0 : cfg.aspect == 2 ? 16.0 / 9.0 : (double)FB_W / src_h;
}
static double pixel_aspect(void) { return cfg.aspect == 0 ? 1.0 : 1.25; }
static int integer_fill(void) {   /* Integer + widescreen on a fixed screen: fill the width with the level */
    if (cfg.scaling != 0 || !widescreen_on()) return 0;
    int k = out_h / (cfg.overscan ? FB_H - 2 * OVERSCAN : FB_H);
    while (k > 1 && FB_W * k * pixel_aspect() > out_w + 0.5) k--;
    return k < 1 ? 1 : k;
}
static void fill_extent(int k, int *ext_y, int *ext_x) {
    int base = cfg.overscan ? FB_H - 2 * OVERSCAN : FB_H, ov = cfg.overscan ? OVERSCAN : 0;
    int bars = out_h - base * k, bar = bars - bars / 2;
    *ext_y = bar > 0 ? (bar + k - 1) / k : 0;
    if (*ext_y > WS_VBAND + ov) *ext_y = WS_VBAND + ov;
    double px = k * pixel_aspect(), bar_x = (out_w - FB_W * px) / 2;
    *ext_x = bar_x > 0 ? (int)ceil(bar_x / px - 1e-6) : 0;
    if (*ext_x > WS_BAND) *ext_x = WS_BAND;
}
static void source_rect(rect *src) {
    int k = integer_fill();
    src->y = cfg.overscan ? OVERSCAN : 0;
    src->h = cfg.overscan ? FB_H - 2 * OVERSCAN : FB_H;
    if (k) {
        int ey, ex;
        fill_extent(k, &ey, &ex);
        src->x = WS_BAND - ex; src->w = FB_W + 2 * ex;
        src->y += WS_VBAND - ey; src->h += 2 * ey;
    } else if (widescreen_on()) {
        src->w = widescreen_visible_width(src->h, pixel_aspect(), target_aspect(src->h));
        src->x = (WS_W - src->w) / 2;
        src->y += WS_VBAND;
    } else {
        src->x = 0; src->w = FB_W;
    }
}
static int walk_band(void) {
    if (!cfg.walk_to_edge || !widescreen_on()) return 0;
    int k = integer_fill();
    if (k) {
        double px = k * pixel_aspect(), bar = (out_w - FB_W * px) / 2;
        int b = bar > 0 ? (int)(bar / px + 1e-6) : 0;
        return b > WS_BAND ? WS_BAND : b;
    }
    rect src;
    source_rect(&src);
    return WS_BAND - src.x;
}
static void dest_rect(const rect *src, rect *dst) {
    double aspect = target_aspect(src->h);
    int w, h, k = integer_fill();
    if (k) {
        int ey, ex, base = cfg.overscan ? FB_H - 2 * OVERSCAN : FB_H;
        fill_extent(k, &ey, &ex);
        double px = k * pixel_aspect();
        dst->y = (out_h - base * k) / 2 - ey * k; dst->h = src->h * k;
        dst->x = (int)floor((out_w - FB_W * px) / 2 - ex * px + 0.5); dst->w = (int)floor(src->w * px + 0.5);
        return;
    }
    if (cfg.scaling == 2) { dst->x = 0; dst->y = 0; dst->w = out_w; dst->h = out_h; return; }
    if (cfg.scaling == 0) {
        k = out_h / src->h;
        if (k < 1) k = 1;
        while (k > 1 && (int)(src->h * k * aspect + 0.5) > out_w) k--;
        h = src->h * k;
        w = (int)(h * aspect + 0.5);
    } else {
        w = out_w; h = (int)(w / aspect + 0.5);
        if (h > out_h) { h = out_h; w = (int)(h * aspect + 0.5); }
    }
    dst->x = (out_w - w) / 2; dst->y = (out_h - h) / 2; dst->w = w; dst->h = h;
}

/* the part src of the machine's picture (or of the widescreen canvas) as RGBA in frame_rgba */
static void frame_to_rgba(const rect *src) {
    const uint8_t *fb = ppu.fb + src->y * FB_W + src->x, *emph = ppu.line_emph + src->y;
    int stride = FB_W;
    frame_w = src->w; frame_h = src->h;
    if (widescreen_on()) {
        int level = widescreen_render(wide_fb, wide_emph, src->x, src->y, src->w, src->h);
        if (!level && cfg.overscan && integer_fill())
            for (int y = 0; y < frame_h; y++) {
                int line = src->y + y - WS_VBAND;
                if ((line >= 0 && line < OVERSCAN) || (line >= FB_H - OVERSCAN && line < FB_H)) {
                    memset(wide_fb + (size_t)y * frame_w, cart.vs_ppu == 5 ? 0x14 : 0x0F, (size_t)frame_w);
                    wide_emph[y] = 0;
                }
            }
        fb = wide_fb; emph = wide_emph; stride = frame_w;
    }
    for (int y = 0; y < frame_h; y++) {
        const uint32_t *pal = palette_abgr + ((emph[y] >> 5) & 7) * 64;
        const uint8_t *s = fb + (size_t)y * stride;
        uint32_t *d = frame_rgba + (size_t)y * frame_w;
        for (int x = 0; x < frame_w; x++) d[x] = pal[s[x] & 0x3F];
    }
}

/* ---------------------------------------------------------------- save states: saves/vssmb.state1..9 */
static void slot_path(int slot, char *out, size_t n) { snprintf(out, n, "%s/saves/vssmb.state%d", DATA_DIR, slot); }

int app_state_exists(int slot, char *when, int n) {
    char p[256];
    struct stat st;
    slot_path(slot, p, sizeof p);
    if (stat(p, &st) != 0) return 0;
    time_t t = st.st_mtime;
    struct tm tmv;
    if (localtime_r(&t, &tmv)) strftime(when, (size_t)n, "%d/%m %H:%M", &tmv);
    else snprintf(when, (size_t)n, "rồi");
    return 1;
}

void app_state_save(void) {
    if (!rom_ok) return;
    char p[256], tmp[260];
    slot_path(cfg.state_slot, p, sizeof p);
    snprintf(tmp, sizeof tmp, "%s.tmp", p);
    void *buf = malloc(st_size);
    int ok = buf && nes_state_save(buf, st_size) == 0;
    if (ok) {
        FILE *f = fopen(tmp, "wb");
        ok = f && fwrite(buf, 1, st_size, f) == st_size;
        if (f) fclose(f);
        if (ok) ok = replace_file(tmp, p) == 0;
    }
    free(buf);
    if (ok) app_toast("Đã lưu trạng thái vào ô %d", cfg.state_slot);
    else app_toast("Không ghi được ô %d", cfg.state_slot);
    app_log("state save slot %d: %s", cfg.state_slot, ok ? "ok" : "failed");
}

void app_state_load(void) {
    if (!rom_ok) return;
    char p[256];
    slot_path(cfg.state_slot, p, sizeof p);
    FILE *f = fopen(p, "rb");
    if (!f) { app_toast("Ô %d đang trống", cfg.state_slot); return; }
    void *buf = malloc(st_size);
    size_t n = buf ? fread(buf, 1, st_size, f) : 0;
    fclose(f);
    if (n == st_size && nes_state_load(buf, st_size) == 0) {
        apu_flush_samples();
        audio_out_clear();
        rewind_clear();
        app_toast("Đã tải trạng thái ô %d", cfg.state_slot);
        app_menu_close();
    } else {
        app_toast("Ô %d: trạng thái của bản khác, không tải được", cfg.state_slot);
    }
    free(buf);
}

/* ---------------------------------------------------------------- the menu's actions */
static uint32_t suppress;   /* buttons held when the menu closed: ignored by the game until let go */
static uint32_t held_now;

void app_menu_close(void) {
    if (!menu_open_ && !menu_is_open()) return;
    menu_open_ = 0;
    menu_close();   /* both flags: the game's loop and the menu's drawing (closing only the first left the menu on screen) */
    suppress = held_now;
    audio_out_clear();
    config_save();
}
void app_reset_game(void) { power_on(); app_toast("Đã bật lại thùng máy"); app_menu_close(); }
void app_insert_coin(void) { coin_timer = COIN_FRAMES; app_toast("Đã bỏ 1 xu"); app_menu_close(); }
void app_quit(void) { config_save(); running = 0; }
void app_apply_graphics(void) {
    ppu_no_sprite_limit = cfg.no_sprite_limit != 0;
    build_palette();
    config_save();
}
void app_apply_dips(void) { sys.vs_dip = dip_bits(); config_save(); }
void app_apply_audio(void) {
    static int preset = -1;
    if (preset != cfg.audio_latency) { preset = cfg.audio_latency; audio_out_set_preset(preset); }
    config_save();
}
void app_restore_defaults(void) {
    cfg = cfg_defaults;
    app_apply_graphics();
    app_apply_audio();
    app_apply_dips();
    config_save();
    app_toast("Đã khôi phục mặc định");
}
int app_rom_ok(void) { return rom_ok; }
const char *app_rom_error(void) { return rom_error; }

/* ---------------------------------------------------------------- input */
typedef struct { uint32_t held, pressed, released; } buttons;
static buttons btn;
static pad_state pad;
static int combo_menu_lock, combo_perf_lock, touch_used;

static uint32_t stick_dirs(const pad_state *p) {
    uint32_t d = 0;
    if (p->ly < 64) d |= BTN_UP;
    if (p->ly > 192) d |= BTN_DOWN;
    if (p->lx < 64) d |= BTN_LEFT;
    if (p->lx > 192) d |= BTN_RIGHT;
    return d;
}

static unsigned menu_keys(void) {
    static int rep_frames;
    static uint32_t rep_dir;
    uint32_t dirs = (btn.held | stick_dirs(&pad)) & (BTN_UP | BTN_DOWN | BTN_LEFT | BTN_RIGHT);
    uint32_t fire = 0;
    if (dirs != rep_dir) { rep_dir = dirs; rep_frames = 0; fire = dirs; }
    else if (dirs && ++rep_frames > 18 && (rep_frames - 18) % 5 == 0) fire = dirs;
    unsigned k = 0;
    if (fire & BTN_UP) k |= MK_UP;
    if (fire & BTN_DOWN) k |= MK_DOWN;
    if (fire & BTN_LEFT) k |= MK_LEFT;
    if (fire & BTN_RIGHT) k |= MK_RIGHT;
    uint32_t ok = cfg.swap_confirm ? BTN_CIRCLE : BTN_CROSS, back = cfg.swap_confirm ? BTN_CROSS : BTN_CIRCLE;
    if (btn.pressed & ok) k |= MK_OK;
    if (btn.pressed & back) k |= MK_BACK;
    if (btn.pressed & BTN_L1) k |= MK_PREV_TAB;
    if (btn.pressed & BTN_R1) k |= MK_NEXT_TAB;
    return k;
}

/* the pad as the cabinet's buttons (NES bits) plus 2P start */
static uint8_t game_pad(int *start2) {
    uint32_t h = (btn.held | stick_dirs(&pad)) & ~suppress;
    uint8_t n = 0;
    if (h & BTN_UP) n |= 0x10;
    if (h & BTN_DOWN) n |= 0x20;
    if (h & BTN_LEFT) n |= 0x40;
    if (h & BTN_RIGHT) n |= 0x80;
    if ((n & 0x30) == 0x30) n &= (uint8_t)~0x30;   /* never both opposite directions */
    if ((n & 0xC0) == 0xC0) n &= (uint8_t)~0xC0;
    uint32_t jump = cfg.layout ? BTN_CIRCLE : BTN_CROSS, run = cfg.layout ? BTN_CROSS : BTN_SQUARE;
    if (h & jump) n |= 0x01;
    if (h & (run | BTN_R2)) n |= 0x02;
    if ((h & BTN_OPTIONS) && !(btn.held & BTN_TOUCHPAD) && !combo_menu_lock) n |= 0x08;   /* 1P start */
    if (h & (BTN_TRIANGLE | BTN_R1)) n |= 0x04;      /* coin */
    /* the touchpad alone is the coin button: on release, when it was not part of Touchpad + Options */
    static int touch_coin;
    if (touch_coin > 0) { n |= 0x04; touch_coin--; }
    if ((btn.released & BTN_TOUCHPAD) && !touch_used && !(suppress & BTN_TOUCHPAD)) touch_coin = COIN_FRAMES;
    *start2 = (h & BTN_L1) != 0;
    return n;
}

static void read_buttons(void) {
    uint32_t prev = btn.held;
    pad_read(&pad);
    btn.held = pad.buttons;
    btn.pressed = btn.held & ~prev;
    btn.released = prev & ~btn.held;
    held_now = btn.held;
    suppress &= btn.held;   /* a suppressed button counts again once let go */
    if (btn.pressed & BTN_TOUCHPAD) touch_used = 0;
}

/* Touchpad + Options: the menu; L3 + R3: the overlay's next page. Neither reaches the game. */
static void hotkeys(void) {
    int both_menu = (btn.held & BTN_TOUCHPAD) && (btn.held & BTN_OPTIONS);
    if (both_menu && !combo_menu_lock) {
        combo_menu_lock = 1;
        touch_used = 1;
        if (menu_open_) app_menu_close();
        else { menu_open_ = 1; menu_open(); audio_out_clear(); }
        suppress |= BTN_TOUCHPAD | BTN_OPTIONS;
    }
    if (!(btn.held & (BTN_TOUCHPAD | BTN_OPTIONS))) combo_menu_lock = 0;
    int both_perf = (btn.held & BTN_L3) && (btn.held & BTN_R3);
    if (both_perf && !combo_perf_lock) {
        combo_perf_lock = 1;
        cfg.perf_overlay = (cfg.perf_overlay + 1) % PERF_PAGES;
        static const char *const names[] = { "Ẩn", "Gọn", "FPS", "RAM" };
        app_toast("Bảng thông số: %s", names[cfg.perf_overlay]);
        config_save();
        suppress |= BTN_L3 | BTN_R3;
    }
    if (!(btn.held & (BTN_L3 | BTN_R3))) combo_perf_lock = 0;
}

/* ---------------------------------------------------------------- UI layer */
static void draw_toast(void) {
    double t = now_ms();
    if (t >= toast_until || !toast_text[0]) return;
    int w = ui_text_width(FONT_MEDIUM, toast_text) + 64;
    int a = toast_until - t < 400 ? (int)(255 * (toast_until - t) / 400) : 255;
    int x = (UI_W - w) / 2, y = UI_H - 150;
    ui_fill_rounded(x, y, w, 60, 14, RGBA(12, 16, 36, a * 220 / 255));
    ui_frame(x + 3, y + 3, w - 6, 54, 2, RGBA(200, 76, 12, a));
    ui_text(FONT_MEDIUM, x + 32, y + 10, RGBA(255, 255, 255, a), toast_text);
}

static void draw_rom_error(void) {
    ui_fill(0, 0, UI_W, UI_H, RGBA(12, 16, 36, 255));
    ui_text_center(FONT_LARGE, UI_W / 2, 360, RGBA(252, 188, 60, 255), "VS. SUPER MARIO BROS.");
    ui_text_center(FONT_MEDIUM, UI_W / 2, 470, RGBA(255, 255, 255, 255), "Không nạp được ROM của trò chơi.");
    ui_text_center(FONT_SMALL, UI_W / 2, 530, RGBA(180, 190, 210, 255), rom_error);
    ui_text_center(FONT_SMALL, UI_W / 2, 580, RGBA(180, 190, 210, 255),
                   "Đặt vssmb.nes vào " DATA_DIR " rồi mở lại game.");
    ui_text_center(FONT_SMALL, UI_W / 2, 700, RGBA(180, 190, 210, 255), ICON_TOUCHPAD " + " ICON_OPTIONS "  Menu");
}

static int ui_had_content;
static void draw_ui(void) {
    int perf_on = cfg.perf_overlay != PERF_HIDDEN, toast_on = now_ms() < toast_until;
    int want = menu_open_ || perf_on || toast_on || !rom_ok;
    if (!want) {
        if (ui_had_content) { ui_clear(); ui_had_content = 0; }
        return;
    }
    ui_clear();
    if (!rom_ok) draw_rom_error();
    if (perf_on && !menu_open_) perf_draw(cfg.perf_overlay);
    menu_draw();
    draw_toast();
    ui_had_content = 1;
}

/* ---------------------------------------------------------------- backdrop: the picture beside the game */
static void load_backdrop(void) {
    const int w = 960, h = 540;
    FILE *f = fopen("/app0/assets/backdrop_960x540.rgba", "rb");
    if (!f) f = fopen(DATA_DIR "/backdrop_960x540.rgba", "rb");
    if (!f) { app_log("backdrop: none"); return; }
    backdrop = malloc((size_t)w * h * 4);
    if (backdrop && fread(backdrop, 1, (size_t)w * h * 4, f) == (size_t)w * h * 4) {
        vkp_set_backdrop(backdrop, w, h);
        app_log("backdrop: %dx%d", w, h);
    }
    fclose(f);
    free(backdrop);
    backdrop = NULL;
}

/* ---------------------------------------------------------------- ROM */
static void load_rom(void) {
    const char *paths[] = { "/app0/rom/vssmb.nes", DATA_DIR "/vssmb.nes", DATA_DIR "/suprmrio.zip" };
    const char *path = NULL;
    for (int i = 0; i < 3 && !path; i++) if (file_exists(paths[i])) path = paths[i];
    if (!path) { snprintf(rom_error, sizeof rom_error, "Không có file ROM (vssmb.nes)."); app_log("rom: none found"); return; }
    if (nes_load(path) != 0) { snprintf(rom_error, sizeof rom_error, "File %s không phải ROM NES hợp lệ.", path); app_log("rom: %s failed", path); return; }
    const char *known = cart_known_name();
    int native = recomp_fits_cart();
    app_log("rom: %s | %s | SHA-1 %s CRC32 %08X | %s", path, known ? known : "unknown", cart.sha1_hex, cart.crc32,
            native ? "native (recompiled)" : "interpreter");
    if (!known && !native) {
        snprintf(rom_error, sizeof rom_error, "ROM sai bản (SHA-1 %s), cần bản VS. Super Mario Bros. của thùng máy.", cart.sha1_hex);
        return;
    }
    /* the Vs. board scrolls sideways: vertical mirroring. A .nes made with horizontal mirroring (0x30 in byte 6)
       draws the columns ahead over the screen shown (hills cut in half, blocks in the sky) */
    if (known && !cart.four_screen && !cart.mirroring) {
        app_log("rom: header says horizontal mirroring, using vertical (the Vs. board's)");
        cart.mirroring = 1;
        mapper_set_mirroring(1);
    }
    sys.use_recomp = native != 0;
    rom_ok = 1;
    widescreen_attach();
}

/* ---------------------------------------------------------------- main */
int main(void) {
#if VSSMB_PS5
    ps5_klog_capture_stderr("[vssmb] ");
#endif
#if VSSMB_PS5
    make_dir("/data/gameswitch2");
#endif
    make_dir(DATA_DIR);
    make_dir(DATA_DIR "/saves");
    make_dir(DATA_DIR "/logs");
    make_dir(DATA_DIR "/cache");
    make_dir(DATA_DIR "/radv-shader-cache");
    log_file = fopen(DATA_DIR "/logs/vssmb.log", "w");
    app_log("VS. Super Mario Bros. PS5 | %s | build %s%s", VSSMB_TITLE_ID, VSSMB_BUILD_ID, VSSMB_TEST_BUILD ? " (test)" : "");
    config_load();
    /* rule 13: compiled shaders go to the disk in the data folder, before Vulkan is loaded (never /app0, never RAM only) */
    setenv("MESA_SHADER_CACHE_DIR", DATA_DIR "/radv-shader-cache", 1);
    setenv("MESA_SHADER_CACHE_MAX_SIZE", "64M", 1);   /* one pipeline: measured well under 1 MiB */
    load_env_file();
    perf_init(DATA_DIR);

    static const int want_h[] = { 0, 1080, 1440, 2160 };
    if (!vkp_init(want_h[cfg.output_res])) {
        app_log("fatal: no picture (Vulkan)");
#if VSSMB_PS5
        sceSystemServiceHideSplashScreen();
#endif
        return 1;
    }
    double hz;
    vkp_output(&out_w, &out_h, &hz);
    menu_set_info(vkp_describe(), perf_is_pro());
#if VSSMB_PS5
    sceSystemServiceHideSplashScreen();
#endif
    load_backdrop();
    if (!audio_out_init(SAMPLE_RATE, cfg.audio_latency)) app_log("audio: off");
    pad_init();

    load_rom();
    if (rom_ok) {
        ppu_no_sprite_limit = cfg.no_sprite_limit != 0;
        build_palette();
        st_size = nes_state_size();
        rw_state = malloc(st_size);
        ra_state = malloc(st_size);
        if (!rewind_init(st_size, 32u << 20)) app_log("rewind: out of memory, off");
        power_on();
        app_toast(ICON_TRIANGLE " Bỏ xu   " ICON_OPTIONS " Bắt đầu   " ICON_TOUCHPAD "+" ICON_OPTIONS " Menu   " ICON_L3 "+" ICON_R3 " Bảng thông số");
    }

    char scale_desc[96] = "", out_desc[64];
    snprintf(out_desc, sizeof out_desc, "%dx%d @ %.2f Hz", out_w, out_h, hz);
    double t_prev = now_ms();
    while (running) {
        double t0 = now_ms();
        read_buttons();
        hotkeys();
        int context = PAD_CTX_MENU;

        if (menu_open_) {
            menu_input(menu_keys());
        } else if (rom_ok) {
            widescreen_walk = walk_band();
            int start2;
            uint8_t np = game_pad(&start2);
            if (cfg.rewind && (btn.held & BTN_L2) && !(suppress & BTN_L2)) {
                redo_hold = REDO_WINDOW;
                if (rewind_pop(rw_state)) {
                    nes_state_load(rw_state, st_size);
                    apu_flush_samples();
                    vs_input(np, start2);
                    nes_run_frame();
                    audio_out_pump(0, cfg.volume);
                    app_toast("«« Tua lại   còn %d giây", rewind_count() * 2 / 60);
                } else {
                    app_toast("«« Tua lại   (đã về đầu)");
                }
                toast_until = now_ms() + 300;
            } else {
                vs_input(np, start2);
                nes_run_frame();
                audio_out_pump(0, cfg.volume);
                game_frames++;
                if (redo_hold > 0) redo_hold--;
                if (cfg.rewind && !(game_frames & 1) && !(redo_hold > 0 && rewind_redo_count() > 0)) {
                    nes_state_save(rw_state, st_size);
                    rewind_push(rw_state);
                }
            }
            int playing = ram[0x0770] == 2;   /* OperMode: 0 title / demo, 1 credited, 2 playing */
            context = playing ? PAD_CTX_PLAYING : PAD_CTX_ATTRACT;
        }
        pad_frame(rom_ok ? ram : NULL, context);
        double t_emu = now_ms();

        /* the picture: the frame the game reaches `runahead` frames from now with this input, then back */
        rect src, dst;
        if (rom_ok) {
            source_rect(&src);
            if (!menu_open_ && cfg.runahead > 0 && !(btn.held & BTN_L2 && cfg.rewind)) {
                nes_state_save(ra_state, st_size);
                for (int i = 0; i < cfg.runahead; i++) nes_run_frame();
                frame_to_rgba(&src);
                nes_state_load(ra_state, st_size);
            } else if (!menu_open_) {
                frame_to_rgba(&src);
            }
        } else {
            src = (rect){ 0, 0, FB_W, FB_H };
            memset(frame_rgba, 0, sizeof frame_rgba);
        }
        src.w = frame_w; src.h = frame_h;
        dest_rect(&src, &dst);
        draw_ui();

        vkp_params vp;
        memset(&vp, 0, sizeof vp);
        vp.dst[0] = (float)dst.x; vp.dst[1] = (float)dst.y; vp.dst[2] = (float)dst.w; vp.dst[3] = (float)dst.h;
        vp.src[0] = 0; vp.src[1] = 0; vp.src[2] = (float)frame_w; vp.src[3] = (float)frame_h;
        static const float strengths[] = { 0.45f, 0.7f, 1.0f };
        vp.strength = strengths[cfg.shader_strength];
        vp.back_dim = 0.55f;
        vp.filter_mode = cfg.filter;
        vp.fx = cfg.shader;
        vp.back_on = cfg.backdrop && (dst.x > 0 || dst.y > 0);
        double t_draw = now_ms();
        if (!vkp_frame(frame_rgba, frame_w, frame_h, &vp, !ui_empty)) {
            app_log("fatal: present failed");
            break;
        }
        double t_end = now_ms();
        perf_frame(t_end - t_prev, t_emu - t0, t_draw - t_emu, t_end - t_draw);
        t_prev = t_end;
        static int info_tick;
        if (++info_tick >= 30) {
            info_tick = 0;
            snprintf(scale_desc, sizeof scale_desc, "%dx%d › %dx%d", frame_w, frame_h, dst.w, dst.h);
            perf_set_info(out_desc, scale_desc, vkp_gpu_ms(), audio_out_queued_ms(), audio_out_underruns());
        }
    }

    app_log("quit after %d frames", game_frames);
    config_save();
    pad_shutdown();
    audio_out_shutdown();
    perf_shutdown();
    vkp_shutdown();
    rewind_shutdown();
    if (log_file) fclose(log_file);
    return 0;
}
