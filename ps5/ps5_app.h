/* ps5_app.h - what the PS5 frontend's modules share: the settings, the log, the actions the menu calls */
#ifndef PS5_APP_H
#define PS5_APP_H
#include <stdint.h>

#ifndef VSSMB_TITLE_ID
#define VSSMB_TITLE_ID "PPSA94845"
#endif
#ifndef VSSMB_TEST_BUILD
#define VSSMB_TEST_BUILD 0
#endif
#ifndef VSSMB_PS5
#define VSSMB_PS5 0
#endif
#ifndef VSSMB_BUILD_ID
#define VSSMB_BUILD_ID "local"
#endif
#ifndef DATA_DIR
#define DATA_DIR "/data/gameswitch2/" VSSMB_TITLE_ID
#endif
#define GAME_NAME "VS. Super Mario Bros."

typedef struct {
    /* Hình ảnh */
    int aspect;          /* 0 square pixels (8:7), 1 4:3 CRT, 2 16:9 widescreen */
    int scaling;         /* 0 integer, 1 fit, 2 stretch */
    int filter;          /* 0 nearest, 1 linear, 2 sharp */
    int shader;          /* 0 off, 1 scanlines, 2 CRT, 3 CRT curved */
    int shader_strength; /* 0 light, 1 medium, 2 strong */
    int colors;          /* 0 arcade (RGB), 1 NES */
    int overscan;        /* crop 8 lines top and bottom */
    int no_sprite_limit;
    int walk_to_edge;    /* widescreen: the player may walk into the left band */
    int backdrop;        /* 0 black, 1 the backdrop picture beside the game */
    int output_res;      /* 0 auto, 1 1080p, 2 1440p, 3 2160p (at the next start) */
    /* Âm thanh */
    int volume;          /* 0..100 */
    int audio_latency;   /* 0 low, 1 normal, 2 safe */
    /* Điều khiển */
    int layout;          /* 0: ✕ jump, □ run; 1: ○ jump, ✕ run (the NES pad's places) */
    int swap_confirm;    /* menus: 0 ✕ confirms, 1 ○ confirms */
    int rumble;          /* 0 off, 1 light, 2 medium, 3 strong */
    int triggers;        /* adaptive triggers: 0 off, 1 light, 2 medium, 3 strong */
    int rewind;          /* hold L2 to rewind */
    int runahead;        /* 0 off, 1..2 frames shown ahead (less input lag) */
    /* Thùng máy (DIP switches) */
    int coinage;         /* 0 free play, 1..7 = 1c/1c, 2c/1c, 3c/1c, 1c/2c, 1c/3c, 1c/4c, 1c/5c */
    int lives;           /* 0 three, 1 two */
    int bonus;           /* 0..3: 100 / 150 / 200 / 250 coins for an extra life */
    int fast_timer;
    int continue_lives;  /* 0 four, 1 three */
    /* khác */
    int state_slot;      /* 1..9 */
    int perf_overlay;    /* 0 hidden, 1 compact, 2 FPS, 3 RAM */
} app_config;

extern app_config cfg;

void app_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void config_save(void);

/* the menu's actions */
void app_menu_close(void);
void app_reset_game(void);
void app_state_save(void);
void app_state_load(void);
int  app_state_exists(int slot, char *when, int n);
void app_insert_coin(void);
void app_quit(void);
void app_restore_defaults(void);
void app_apply_graphics(void);     /* palette, sprite limit, widescreen walk */
void app_apply_dips(void);
void app_apply_audio(void);
void app_toast(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
int  app_rom_ok(void);
const char *app_rom_error(void);

/* pad buttons, as read from libScePad */
enum {
    BTN_L3 = 0x0002, BTN_R3 = 0x0004, BTN_OPTIONS = 0x0008,
    BTN_UP = 0x0010, BTN_RIGHT = 0x0020, BTN_DOWN = 0x0040, BTN_LEFT = 0x0080,
    BTN_L2 = 0x0100, BTN_R2 = 0x0200, BTN_L1 = 0x0400, BTN_R1 = 0x0800,
    BTN_TRIANGLE = 0x1000, BTN_CIRCLE = 0x2000, BTN_CROSS = 0x4000, BTN_SQUARE = 0x8000,
    BTN_TOUCHPAD = 0x100000,
};
#endif
