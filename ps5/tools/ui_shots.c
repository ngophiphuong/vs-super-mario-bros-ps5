/* ui_shots.c - PC harness: draws the menu (every tab) and the overlay pages into the UI canvas and writes raw RGBA
   files, to check the Vietnamese text before a build goes to the console. tools/ui_shots.py composes the PNGs. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ps5_app.h"
#include "ps5_menu.h"
#include "ps5_perf.h"
#include "ps5_ui.h"

app_config cfg = { .filter = 2, .shader_strength = 1, .walk_to_edge = 1, .backdrop = 1, .volume = 80, .audio_latency = 1,
                   .rumble = 2, .triggers = 2, .rewind = 1, .runahead = 1, .coinage = 1, .state_slot = 2, .perf_overlay = 2 };
void app_log(const char *fmt, ...) {}
void config_save(void) {}
void app_menu_close(void) {}
void app_reset_game(void) {}
void app_state_save(void) {}
void app_state_load(void) {}
int app_state_exists(int slot, char *when, int n) { if (slot == 2) { snprintf(when, n, "08/12 18:30"); return 1; } return 0; }
void app_insert_coin(void) {}
void app_quit(void) {}
void app_restore_defaults(void) {}
void app_apply_graphics(void) {}
void app_apply_dips(void) {}
void app_apply_audio(void) {}
void app_toast(const char *fmt, ...) {}
int app_rom_ok(void) { return 1; }
const char *app_rom_error(void) { return ""; }

static void dump(const char *dir, const char *name) {
    char p[512];
    snprintf(p, sizeof p, "%s/%s.rgba", dir, name);
    FILE *f = fopen(p, "wb");
    fwrite(ui_px, 1, sizeof ui_px, f);
    fclose(f);
}

int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : ".";
    menu_set_info("AMD Radeon (RADV) | 3840x2160 @ 59.94 Hz | B8G8R8A8_UNORM", 1);
    menu_open();
    for (int t = 0; t < 6; t++) {
        ui_clear();
        menu_draw();
        char n[32];
        snprintf(n, sizeof n, "menu_tab%d", t);
        dump(dir, n);
        if (t == 1) { menu_input(MK_DOWN); menu_input(MK_DOWN); ui_clear(); menu_draw(); dump(dir, "menu_tab1_row3"); }
        menu_input(MK_NEXT_TAB);
    }
    perf_init(dir);
    for (int i = 0; i < 300; i++) perf_frame(16.68 + (i % 37 == 0 ? 6 : 0), 0.6, 0.9, 15.1);
    perf_set_info("3840x2160 @ 59.94 Hz", "256x240 › 2304x2160", 0.31, 42, 0);
    for (int pg = 1; pg <= 3; pg++) {
        ui_clear();
        perf_draw(pg);
        char n[32];
        snprintf(n, sizeof n, "perf%d", pg);
        dump(dir, n);
    }
    return 0;
}
