/* ps5_menu.c - see ps5_menu.h. Every string the player sees is Vietnamese. */
#include "ps5_menu.h"
#include "ps5_app.h"
#include "ps5_ui.h"
#include <stdio.h>
#include <string.h>

enum { IT_CHOICE, IT_ACTION, IT_PERCENT, IT_INFO };

typedef struct {
    int kind;
    const char *label;
    int *value;
    int count;
    const char *const *names;
    void (*apply)(void);
    const char *help;
} item;

typedef struct { const char *name; const item *items; int count; } tab;

static int open_, cur_tab, cur_row[8];
static char display_info[160], machine_info[80];
static int restore_armed;   /* frames left to press Khôi phục mặc định again */

/* ---- the choices ---- */
static const char *const off_on[] = { "Tắt", "Bật" };
static const char *const aspects[] = { "Điểm ảnh vuông (8:7)", "Màn CRT 4:3", "Màn rộng 16:9" };
static const char *const scalings[] = { "Số nguyên (sắc nhất)", "Vừa màn hình", "Kéo giãn hết màn" };
static const char *const filters[] = { "Điểm ảnh sắc nét", "Mượt", "Sắc nét mịn" };
static const char *const shaders[] = { "Tắt", "Vạch quét", "CRT", "CRT cong" };
static const char *const strengths[] = { "Nhẹ", "Vừa", "Mạnh" };
static const char *const palettes[] = { "Máy arcade (RGB)", "Máy NES" };
static const char *const backdrops[] = { "Đen", "Ảnh nền" };
static const char *const resolutions[] = { "Tự động", "1080p", "1440p", "4K (2160p)" };
static const char *const runaheads[] = { "Tắt", "1 khung (như máy thật)", "2 khung" };
static const char *const layouts[] = { ICON_CROSS " Nhảy  ·  " ICON_SQUARE " Chạy", ICON_CIRCLE " Nhảy  ·  " ICON_CROSS " Chạy (kiểu NES)" };
static const char *const confirms[] = { ICON_CROSS " xác nhận  ·  " ICON_CIRCLE " quay lại", ICON_CIRCLE " xác nhận  ·  " ICON_CROSS " quay lại" };
static const char *const levels[] = { "Tắt", "Nhẹ", "Vừa", "Mạnh" };
static const char *const coinages[] = { "Chơi miễn phí", "1 xu = 1 lượt", "2 xu = 1 lượt", "3 xu = 1 lượt",
                                         "1 xu = 2 lượt", "1 xu = 3 lượt", "1 xu = 4 lượt", "1 xu = 5 lượt" };
static const char *const lives_n[] = { "3 mạng", "2 mạng" };
static const char *const bonuses[] = { "100 xu", "150 xu", "200 xu", "250 xu" };
static const char *const timers[] = { "Bình thường", "Nhanh" };
static const char *const continues[] = { "4 mạng", "3 mạng" };
static const char *const slots[] = { "Ô 1", "Ô 2", "Ô 3", "Ô 4", "Ô 5", "Ô 6", "Ô 7", "Ô 8", "Ô 9" };
static const char *const overlays[] = { "Ẩn", "Gọn (1 dòng)", "FPS", "RAM" };

static int slot_index;   /* cfg.state_slot - 1 */
static void apply_slot(void) { cfg.state_slot = slot_index + 1; config_save(); }
static void apply_cfg(void) { config_save(); }
static void act_resume(void) { app_menu_close(); }

#define CHOICE(lbl, var, names, fn, help) { IT_CHOICE, lbl, &cfg.var, (int)(sizeof names / sizeof names[0]), names, fn, help }

static const item tab_play[] = {
    { IT_ACTION, "Tiếp tục chơi", NULL, 0, NULL, act_resume, "Đóng menu, chơi tiếp." },
    { IT_ACTION, "Bỏ xu", NULL, 0, NULL, app_insert_coin, "Như bỏ một đồng xu vào thùng máy (khi không để Chơi miễn phí)." },
    { IT_ACTION, "Chơi lại từ đầu", NULL, 0, NULL, app_reset_game, "Tắt rồi bật lại thùng máy; công tắc ở tab Thùng máy có hiệu lực." },
    { IT_CHOICE, "Ô lưu trạng thái", &slot_index, 9, slots, apply_slot, NULL },
    { IT_ACTION, "Lưu trạng thái", NULL, 0, NULL, app_state_save, "Lưu đúng khoảnh khắc này vào ô đang chọn." },
    { IT_ACTION, "Tải trạng thái", NULL, 0, NULL, app_state_load, "Quay về khoảnh khắc đã lưu ở ô đang chọn." },
};
static const item tab_video[] = {
    CHOICE("Tỉ lệ khung hình", aspect, aspects, app_apply_graphics, "Màn rộng 16:9 vẽ thêm phần màn chơi hai bên, không kéo giãn hình."),
    CHOICE("Phóng to", scaling, scalings, app_apply_graphics, "Số nguyên: mỗi điểm ảnh to đều nhau (4K = 9 lần)."),
    CHOICE("Bộ lọc", filter, filters, app_apply_graphics, "Sắc nét mịn: giữ điểm ảnh nét nhưng không răng cưa khi phóng lẻ."),
    CHOICE("Hiệu ứng màn CRT", shader, shaders, app_apply_graphics, "Giả lập màn hình ống của thùng máy."),
    CHOICE("Độ mạnh hiệu ứng", shader_strength, strengths, app_apply_graphics, NULL),
    CHOICE("Bảng màu", colors, palettes, app_apply_graphics, "Máy arcade: đúng màu màn RGB của thùng máy VS. Máy NES: màu bản NES."),
    CHOICE("Cắt viền trên và dưới", overscan, off_on, app_apply_graphics, "Bỏ 8 dòng trên và dưới như TV đời cũ."),
    CHOICE("Chống nháy hình", no_sprite_limit, off_on, app_apply_graphics, "Vẽ mọi sprite trên một dòng, hết nháy khi nhiều quái."),
    CHOICE("Màn rộng: đi vào dải trái", walk_to_edge, off_on, app_apply_graphics, "Ở màn rộng, cho Mario đi tiếp vào phần màn chơi bên trái."),
    CHOICE("Nền hai bên", backdrop, backdrops, app_apply_graphics, "Ảnh nền sau khung game thay cho viền đen."),
    CHOICE("Tín hiệu ra TV", output_res, resolutions, apply_cfg, "(mở lại game để áp dụng) Tự động: 4K nếu TV nhận 4K 60 Hz."),
};
static const item tab_audio[] = {
    { IT_PERCENT, "Âm lượng", &cfg.volume, 11, NULL, app_apply_audio, "Âm lượng tiếng của thùng máy (nhạc và hiệu ứng chung một kênh)." },
};
static const item tab_controls[] = {
    CHOICE("Bố cục nút", layout, layouts, apply_cfg, "R2 luôn là Chạy (có cò thích ứng)."),
    CHOICE("Nút trong menu", swap_confirm, confirms, apply_cfg, NULL),
    CHOICE("Rung", rumble, levels, apply_cfg, "Rung khi đạp quái, đội gạch, ăn nấm, chết..."),
    CHOICE("Cò thích ứng (R2)", triggers, levels, apply_cfg, "Cò R2 nặng nhẹ theo lúc chơi: Mario lửa bắn cạch cạch, có sao thì rung."),
    CHOICE("Giữ L2 để tua lại", rewind, off_on, apply_cfg, "Giữ L2 để quay ngược thời gian vài phút gần nhất."),
    CHOICE("Chạy trước (giảm độ trễ)", runahead, runaheads, apply_cfg, "Hiện trước khung hình sắp tới: nút bấm ăn ngay như trên TV đời cũ."),
    { IT_INFO, "Di chuyển", NULL, 0, NULL, NULL, ICON_DPAD " hoặc cần trái" },
    { IT_INFO, "Bắt đầu 1P  ·  2P", NULL, 0, NULL, NULL, ICON_OPTIONS "  ·  " ICON_L1 },
    { IT_INFO, "Bỏ xu", NULL, 0, NULL, NULL, ICON_TRIANGLE "  ·  " ICON_R1 "  ·  " ICON_TOUCHPAD },
    { IT_INFO, "Menu Tuỳ chọn (mở / đóng)", NULL, 0, NULL, NULL, ICON_TOUCHPAD " + " ICON_OPTIONS },
    { IT_INFO, "Bảng thông số", NULL, 0, NULL, NULL, ICON_L3 " + " ICON_R3 },
};
static const char *const dip_help = "Thùng máy đọc công tắc lúc bật máy: chọn Chơi lại từ đầu để áp dụng.";
static const item tab_cabinet[] = {
    CHOICE("Xu cho mỗi lượt chơi", coinage, coinages, app_apply_dips, NULL),
    CHOICE("Số mạng", lives, lives_n, app_apply_dips, NULL),
    CHOICE("Thêm 1 mạng khi đủ", bonus, bonuses, app_apply_dips, NULL),
    CHOICE("Đồng hồ", fast_timer, timers, app_apply_dips, NULL),
    CHOICE("Số mạng khi chơi tiếp", continue_lives, continues, app_apply_dips, NULL),
};
static void act_restore(void) {
    if (restore_armed) { restore_armed = 0; app_restore_defaults(); slot_index = cfg.state_slot - 1; }
    else restore_armed = 180;
}
static const item tab_info[] = {
    CHOICE("Bảng FPS & RAM (L3 + R3)", perf_overlay, overlays, apply_cfg, "Ẩn / Gọn / FPS / RAM: kiểm tra hiệu năng và bộ nhớ."),
    { IT_ACTION, "Khôi phục mặc định", NULL, 0, NULL, act_restore, "Đưa mọi tuỳ chọn về như lúc mới cài (không xoá trạng thái đã lưu)." },
    { IT_ACTION, "Thoát trò chơi", NULL, 0, NULL, app_quit, "Lưu cài đặt, nhả tay cầm rồi đóng game." },
    { IT_INFO, "Trò chơi", NULL, 0, NULL, NULL, "VS. Super Mario Bros. (thùng máy 1986)  ·  bản 1.0.2" },
    { IT_INFO, "Mã gói", NULL, 0, NULL, NULL, VSSMB_TITLE_ID "  ·  bản " VSSMB_BUILD_ID },
    { IT_INFO, "Máy", NULL, 0, NULL, NULL, machine_info },
    { IT_INFO, "Màn hình", NULL, 0, NULL, NULL, display_info },
    { IT_INFO, "Bản port", NULL, 0, NULL, NULL, "Recomp 6502 sang C: vs-smb-recomp (MIT)" },
    { IT_INFO, "Phông chữ", NULL, 0, NULL, NULL, "Be Vietnam Pro, PlayStation Icon Font (OFL)" },
    { IT_INFO, "Việt Hóa", NULL, 0, NULL, NULL, "Việt Hóa Bởi PSVIETHOA.COM" },
};

#define TAB(n, a) { n, a, (int)(sizeof a / sizeof a[0]) }
static const tab tabs[] = {
    TAB("Chơi", tab_play), TAB("Hình ảnh", tab_video), TAB("Âm thanh", tab_audio),
    TAB("Điều khiển", tab_controls), TAB("Thùng máy", tab_cabinet), TAB("Hệ thống", tab_info),
};
#define NTABS ((int)(sizeof tabs / sizeof tabs[0]))

void menu_set_info(const char *d, int pro) {
    snprintf(display_info, sizeof display_info, "%s", d ? d : "");
    snprintf(machine_info, sizeof machine_info, "%s", pro ? "PS5 Pro" : "PS5");
}
int menu_is_open(void) { return open_; }
void menu_close(void) { open_ = 0; restore_armed = 0; }

void menu_open(void) {
    open_ = 1;
    slot_index = cfg.state_slot - 1;
    if (slot_index < 0 || slot_index > 8) slot_index = 0;
}

static int selectable(const item *it) { return it->kind != IT_INFO; }

static void move_row(int dir) {
    const tab *t = &tabs[cur_tab];
    int r = cur_row[cur_tab];
    for (int i = 0; i < t->count; i++) {
        r = (r + dir + t->count) % t->count;
        if (selectable(&t->items[r])) break;
    }
    cur_row[cur_tab] = r;
}

static void change(const item *it, int dir) {
    if (!it->value) return;
    if (it->kind == IT_PERCENT) {
        int v = *it->value + dir * 10;
        *it->value = v < 0 ? 0 : v > 100 ? 100 : v;
    } else {
        *it->value = (*it->value + dir + it->count) % it->count;
    }
    if (it->apply) it->apply();
}

void menu_input(unsigned k) {
    if (!open_) return;
    const tab *t = &tabs[cur_tab];
    if (!selectable(&t->items[cur_row[cur_tab]])) move_row(1);
    const item *it = &t->items[cur_row[cur_tab]];
    if (k) restore_armed = (k & MK_OK) && restore_armed ? restore_armed : 0;
    if (k & MK_BACK) { app_menu_close(); return; }
    if (k & MK_PREV_TAB) { cur_tab = (cur_tab + NTABS - 1) % NTABS; return; }
    if (k & MK_NEXT_TAB) { cur_tab = (cur_tab + 1) % NTABS; return; }
    if (k & MK_UP) move_row(-1);
    if (k & MK_DOWN) move_row(1);
    if (k & MK_LEFT) change(it, -1);
    if (k & MK_RIGHT) change(it, 1);
    if (k & MK_OK) {
        if (it->kind == IT_ACTION) it->apply();
        else change(it, 1);
    }
}

/* the look: the game's own colours (sky, brick, coin) around a dark panel */
#define M_SKY    RGBA(92, 148, 252, 255)
#define M_BRICK  RGBA(200, 76, 12, 255)
#define M_COIN   RGBA(252, 188, 60, 255)
#define M_PANEL  RGBA(12, 16, 36, 235)
#define M_TEXT   RGBA(255, 255, 255, 255)
#define M_DIM    RGBA(180, 190, 210, 255)
#define M_SEL    RGBA(200, 76, 12, 200)

void menu_draw(void) {
    if (!open_) return;
    ui_fill(0, 0, UI_W, UI_H, RGBA(0, 0, 0, 120));
    int pw = 1360, ph = 1000, px = (UI_W - pw) / 2, py = (UI_H - ph) / 2;
    ui_fill_rounded(px, py, pw, ph, 22, M_PANEL);
    ui_frame(px + 6, py + 6, pw - 12, ph - 12, 3, M_BRICK);
    /* banner: the game's name */
    ui_fill_rounded(px + 20, py + 20, pw - 40, 96, 14, M_SKY);
    for (int i = 0; i < (pw - 40) / 32; i++) ui_fill(px + 20 + i * 32, py + 104, 30, 12, M_BRICK);   /* a row of bricks */
    ui_text_shadow(FONT_LARGE, px + 48, py + 34, M_TEXT, "VS. SUPER MARIO BROS.");
    ui_text_right(FONT_MEDIUM, px + pw - 48, py + 30, M_COIN, "TUỲ CHỌN");
    ui_text_right(FONT_SMALL, px + pw - 48, py + 70, M_TEXT, "Việt Hóa Bởi PSVIETHOA.COM");
    /* tabs */
    int tx = px + 30, ty = py + 136;
    for (int i = 0; i < NTABS; i++) {
        int w = ui_text_width(FONT_MEDIUM, tabs[i].name) + 36;
        if (i == cur_tab) ui_fill_rounded(tx, ty, w, 46, 10, M_COIN);
        ui_text(FONT_MEDIUM, tx + 18, ty + 4, i == cur_tab ? RGBA(40, 20, 0, 255) : M_DIM, tabs[i].name);
        tx += w + 8;
    }
    ui_text(FONT_SMALL, px + pw - 140, ty + 10, M_DIM, ICON_L1 "  " ICON_R1);
    /* rows */
    const tab *t = &tabs[cur_tab];
    if (!selectable(&t->items[cur_row[cur_tab]])) move_row(1);
    int ry = ty + 64, rx = px + 40, rw = pw - 80;
    const char *help = NULL;
    for (int i = 0; i < t->count; i++) {
        const item *it = &t->items[i];
        int sel = i == cur_row[cur_tab];
        if (sel) { ui_fill_rounded(rx, ry - 4, rw, 46, 10, M_SEL); help = it->help; }
        uint32_t lc = it->kind == IT_INFO ? M_DIM : M_TEXT;
        ui_text(FONT_MEDIUM, rx + 20, ry, lc, it->label);
        char v[200];
        v[0] = 0;
        if (it->kind == IT_CHOICE) {
            int idx = *it->value;
            if (idx < 0 || idx >= it->count) idx = 0;
            snprintf(v, sizeof v, sel ? "‹  %s  ›" : "%s", it->names[idx]);
        } else if (it->kind == IT_PERCENT) {
            snprintf(v, sizeof v, sel ? "‹  %d%%  ›" : "%d%%", *it->value);
        } else if (it->kind == IT_INFO) {
            snprintf(v, sizeof v, "%s", it->help ? it->help : "");
        }
        if (it == &tab_play[3]) {   /* the slot: when it was saved */
            char when[40];
            char extra[80];
            if (app_state_exists(cfg.state_slot, when, sizeof when)) snprintf(extra, sizeof extra, "  (đã lưu %s)", when);
            else snprintf(extra, sizeof extra, "  (trống)");
            strncat(v, extra, sizeof v - strlen(v) - 1);
        }
        ui_text_right(FONT_MEDIUM, rx + rw - 20, ry, it->kind == IT_INFO ? M_TEXT : M_COIN, v);
        ry += 50;
    }
    if (cur_tab == 4) help = dip_help;
    if (restore_armed > 0) { restore_armed--; help = "Bấm lần nữa để khôi phục mặc định."; }
    if (!app_rom_ok()) help = app_rom_error();
    /* help and the buttons */
    ui_hline(px + 30, py + ph - 110, pw - 60, RGBA(255, 255, 255, 60));
    if (help && *help) ui_text(FONT_SMALL, px + 40, py + ph - 96, M_DIM, help);
    char foot[200];
    const char *ok = cfg.swap_confirm ? ICON_CIRCLE : ICON_CROSS, *back = cfg.swap_confirm ? ICON_CROSS : ICON_CIRCLE;
    snprintf(foot, sizeof foot, "%s Chọn    %s Quay lại    " ICON_DPAD " Đổi giá trị    " ICON_L1 " " ICON_R1 " Đổi tab", ok, back);
    ui_text(FONT_SMALL, px + 40, py + ph - 50, M_TEXT, foot);
    ui_text_right(FONT_SMALL, px + pw - 40, py + ph - 50, M_COIN,
                  ICON_TOUCHPAD " Touchpad + " ICON_OPTIONS " Options: Menu     " ICON_L3 " + " ICON_R3 " Bảng thông số");
}
