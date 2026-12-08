/* ps5_perf.c - see ps5_perf.h. The memory numbers come from one thread at 1 Hz (no kernel call per frame); the
   overlay only reads its copy. */
#include "ps5_perf.h"
#include "ps5_ui.h"
#include "ps5_app.h"
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#if VSSMB_PS5
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <ps5platform/heap.h>
#include <ps5platform/memory.h>
#include "ps5_vk.h"
#endif

#define FRAME_HIST 240
#define MEM_HIST 120
#define MIB (1024.0 * 1024.0)

static float frame_ms[FRAME_HIST];
static int frame_pos, frame_count;
static double emu_avg, draw_avg, wait_avg, frame_avg;
static double gpu_ms_now;
static int audio_ms_now;
static unsigned underruns_now;
static char display_desc[160], scale_desc[160];
static char data_dir[256];

static pthread_mutex_t mem_lock = PTHREAD_MUTEX_INITIALIZER;
static mem_snap mem_now;
static float free_hist[MEM_HIST];
static int free_pos, free_count;
static double free_min_mib = -1, free_min_at;
static int is_pro = -1;
static atomic_int running;
static pthread_t mem_thread;
static double start_time;

/* the numbers shown, refreshed twice a second so they can be read */
static double shown_fps, shown_low, shown_frame, shown_peak, shown_emu, shown_draw, shown_wait, shown_gpu;
static double last_text_update;

static double now_s(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

int perf_is_pro(void) { return is_pro > 0; }

/* the safe-RAM thresholds (switch-ps5-port rule 6), MiB: low on, low off, critical on, critical off */
static void thresholds(int *low, int *crit) {
    if (perf_is_pro()) { *low = 1024; *crit = 512; } else { *low = 1536; *crit = 768; }
}

#if VSSMB_PS5
static uint64_t dir_bytes(const char *path, int depth) {
    DIR *d = opendir(path);
    if (!d) return 0;
    uint64_t total = 0;
    struct dirent *e;
    char p[512];
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        snprintf(p, sizeof p, "%s/%s", path, e->d_name);
        struct stat st;
        if (stat(p, &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) { if (depth < 4) total += dir_bytes(p, depth + 1); }
        else total += (uint64_t)st.st_size;
    }
    closedir(d);
    return total;
}

static void *mem_watch(void *arg) {
    (void)arg;
    char path[300];
    snprintf(path, sizeof path, "%s/logs/mem.csv", data_dir);
    FILE *csv = fopen(path, "w");
    snprintf(path, sizeof path, "%s/logs/perf.log", data_dir);
    FILE *plog = fopen(path, "w");
    if (csv) fprintf(csv, "t_s,direct_total_mib,direct_free_mib,largest_mib,flexible_free_mib,free_ranges,heap_mapped_mib,"
                          "heap_in_use_mib,vulkan_mib,shader_cache_kib,fps,low1_fps,emu_ms,gpu_ms,audio_ms,underruns\n");
    int tick = 0;
    uint64_t cache_bytes = 0;
    while (atomic_load(&running)) {
        mem_snap s;
        memset(&s, 0, sizeof s);
        struct ps5_memory_stats ms;
        if (ps5_memory_query(&ms)) {
            s.direct_total = ms.total_bytes; s.direct_free = ms.free_bytes; s.largest = ms.largest_bytes;
            s.flexible_free = ms.flexible_bytes; s.ranges = ms.free_ranges; s.valid = 1;
        }
        struct ps5_heap_stats hs;
        memset(&hs, 0, sizeof hs);
        ps5_heap_stats(&hs);
        s.heap_mapped = hs.mapped_bytes; s.heap_in_use = hs.in_use_bytes; s.heap_peak = hs.peak_bytes;
        s.vk_bytes = vkp_device_bytes();
        if (tick % 10 == 0) {
            snprintf(path, sizeof path, "%s/radv-shader-cache", data_dir);
            cache_bytes = dir_bytes(path, 0);
        }
        s.shader_cache_bytes = cache_bytes;
        if (is_pro < 0 && s.valid) {
            const char *force = getenv("VSSMB_PS5_MODEL");
            if (force && !strcmp(force, "pro")) is_pro = 1;
            else if (force && !strcmp(force, "base")) is_pro = 0;
            else is_pro = s.direct_total >= (uint64_t)12800 * 1024 * 1024;
            app_log("perf: %s, direct memory %.0f MiB", is_pro ? "PS5 Pro" : "PS5", s.direct_total / MIB);
        }
        double t = now_s() - start_time;
        pthread_mutex_lock(&mem_lock);
        mem_now = s;
        float fm = (float)(s.direct_free / MIB);
        free_hist[free_pos] = fm;
        free_pos = (free_pos + 1) % MEM_HIST;
        if (free_count < MEM_HIST) free_count++;
        if (s.valid && (free_min_mib < 0 || fm < free_min_mib)) { free_min_mib = fm; free_min_at = t; }
        pthread_mutex_unlock(&mem_lock);
        int low, crit;
        thresholds(&low, &crit);
        static int warned;
        if (s.valid && fm < low && !warned) { app_log("perf: free memory %.0f MiB is under %d MiB", fm, low); warned = 1; }
        if (csv) {
            fprintf(csv, "%.0f,%.0f,%.0f,%.0f,%.0f,%u,%.1f,%.1f,%.1f,%.0f,%.1f,%.1f,%.2f,%.2f,%d,%u\n", t,
                    s.direct_total / MIB, s.direct_free / MIB, s.largest / MIB, s.flexible_free / MIB, s.ranges,
                    s.heap_mapped / MIB, s.heap_in_use / MIB, s.vk_bytes / MIB, s.shader_cache_bytes / 1024.0,
                    shown_fps, shown_low, shown_emu, gpu_ms_now, audio_ms_now, underruns_now);
            fflush(csv);
        }
        if (plog) {
            fprintf(plog, "t=%.0f fps=%.1f low1=%.1f frame=%.2f emu=%.2f draw=%.2f wait=%.2f gpu=%.2f audio=%dms underruns=%u\n",
                    t, shown_fps, shown_low, shown_frame, shown_emu, shown_draw, shown_wait, gpu_ms_now, audio_ms_now, underruns_now);
            fflush(plog);
        }
        tick++;
        for (int i = 0; i < 10 && atomic_load(&running); i++) usleep(100000);
    }
    if (csv) fclose(csv);
    if (plog) fclose(plog);
    return NULL;
}
#endif

void perf_init(const char *dir) {
    snprintf(data_dir, sizeof data_dir, "%s", dir);
    start_time = now_s();
#if VSSMB_PS5
    atomic_store(&running, 1);
    pthread_create(&mem_thread, NULL, mem_watch, NULL);
#else
    is_pro = 1;
#endif
}

void perf_shutdown(void) {
#if VSSMB_PS5
    if (atomic_load(&running)) { atomic_store(&running, 0); pthread_join(mem_thread, NULL); }
#endif
}

void perf_snapshot(mem_snap *out) {
    pthread_mutex_lock(&mem_lock);
    *out = mem_now;
    pthread_mutex_unlock(&mem_lock);
}

void perf_frame(double f, double emu, double draw, double wait) {
    frame_ms[frame_pos] = (float)f;
    frame_pos = (frame_pos + 1) % FRAME_HIST;
    if (frame_count < FRAME_HIST) frame_count++;
    const double k = 0.05;
    frame_avg += (f - frame_avg) * k;
    emu_avg += (emu - emu_avg) * k;
    draw_avg += (draw - draw_avg) * k;
    wait_avg += (wait - wait_avg) * k;
    double t = now_s();
    if (t - last_text_update >= 0.5 && frame_count > 0) {
        last_text_update = t;
        /* FPS over the last second of frames, 1 % low from the slowest frames of the history */
        double sum = 0, peak = 0;
        int n = 0;
        static float sorted[FRAME_HIST];
        for (int i = 0; i < frame_count; i++) {
            float v = frame_ms[(frame_pos - 1 - i + FRAME_HIST) % FRAME_HIST];
            sorted[i] = v;
            if (sum < 1000.0) { sum += v; n++; }
            if (v > peak) peak = v;
        }
        for (int i = 1; i < frame_count; i++) {   /* insertion sort, descending (240 values, twice a second) */
            float v = sorted[i];
            int j = i - 1;
            while (j >= 0 && sorted[j] < v) { sorted[j + 1] = sorted[j]; j--; }
            sorted[j + 1] = v;
        }
        int idx = frame_count / 100;
        shown_fps = sum > 0 ? n * 1000.0 / sum : 0;
        shown_low = sorted[idx] > 0 ? 1000.0 / sorted[idx] : 0;
        shown_frame = frame_avg; shown_peak = peak;
        shown_emu = emu_avg; shown_draw = draw_avg; shown_wait = wait_avg; shown_gpu = gpu_ms_now;
    }
}

void perf_set_info(const char *display, const char *scale, double gpu_ms, int audio_ms, unsigned underruns) {
    if (display) snprintf(display_desc, sizeof display_desc, "%s", display);
    if (scale) snprintf(scale_desc, sizeof scale_desc, "%s", scale);
    gpu_ms_now = gpu_ms; audio_ms_now = audio_ms; underruns_now = underruns;
}

#define C_TEXT   RGBA(255, 255, 255, 255)
#define C_DIM    RGBA(200, 205, 215, 255)
#define C_TITLE  RGBA(255, 206, 80, 255)
#define C_GOOD   RGBA(110, 230, 120, 255)
#define C_WARN   RGBA(255, 200, 60, 255)
#define C_BAD    RGBA(255, 90, 80, 255)
#define C_PANEL  RGBA(10, 14, 28, 200)

static void row(int x, int *y, const char *label, const char *value, uint32_t vcol) {
    ui_text(FONT_SMALL, x, *y, C_DIM, label);
    ui_text_right(FONT_SMALL, x + 520, *y, vcol, value);
    *y += 30;
}

static uint32_t fps_colour(double fps) { return fps >= 58 ? C_GOOD : fps >= 45 ? C_WARN : C_BAD; }

static int draw_compact(void) {
    char s[96];
    snprintf(s, sizeof s, "%.0f FPS  ·  %.1f ms  ·  GPU %.2f ms", shown_fps, shown_frame, shown_gpu);
    ui_text_shadow(FONT_SMALL, 24, 18, fps_colour(shown_fps), s);
    return 1;
}

static int draw_fps(void) {
    int x = 20, y = 20, w = 560;
    ui_fill_rounded(x, y, w, 610, 14, C_PANEL);
    ui_frame(x, y, w, 610, 2, RGBA(200, 76, 12, 220));
    x += 20; y += 14;
    ui_text(FONT_MEDIUM, x, y, C_TITLE, "HIỆU NĂNG");
    ui_text_right(FONT_SMALL, x + 520, y + 6, C_DIM, "L3 + R3: trang sau");
    y += 44;
    char s[160];
    snprintf(s, sizeof s, "%.0f", shown_fps);
    int wd = ui_text(FONT_LARGE, x, y - 6, fps_colour(shown_fps), s);
    ui_text(FONT_MEDIUM, x + wd + 10, y + 4, C_TEXT, "FPS");
    snprintf(s, sizeof s, "1%% thấp: %.0f FPS", shown_low);
    ui_text_right(FONT_SMALL, x + 520, y + 10, fps_colour(shown_low), s);
    y += 56;
    /* frame time graph with the 60 and 30 fps lines */
    static float g[FRAME_HIST];
    for (int i = 0; i < frame_count; i++) g[i] = frame_ms[(frame_pos - frame_count + i + FRAME_HIST) % FRAME_HIST];
    ui_fill(x, y, 520, 90, RGBA(0, 0, 0, 120));
    ui_graph(x, y, 520, 90, g, frame_count, 40.0f, RGBA(120, 200, 255, 230));
    ui_marker(x, y, 520, 90, 16.7f, 40.0f, RGBA(110, 230, 120, 200));
    ui_marker(x, y, 520, 90, 33.3f, 40.0f, RGBA(255, 200, 60, 200));
    ui_text(FONT_SMALL, x + 4, y + 2, C_DIM, "Thời gian khung (vạch: 16,7 / 33,3 ms)");
    y += 100;
    snprintf(s, sizeof s, "%.2f ms (đỉnh %.1f)", shown_frame, shown_peak); row(x, &y, "Khung hình", s, C_TEXT);
    snprintf(s, sizeof s, "%.2f ms", shown_emu); row(x, &y, "Luồng game (chạy code recomp)", s, C_TEXT);
    snprintf(s, sizeof s, "%.2f ms", shown_draw); row(x, &y, "Vẽ hình + gửi GPU", s, C_TEXT);
    snprintf(s, sizeof s, "%.2f ms", shown_wait); row(x, &y, "Chờ màn hình (vsync)", s, C_TEXT);
    snprintf(s, sizeof s, "%.2f ms (%.0f%%)", shown_gpu, shown_gpu / 16.68 * 100.0); row(x, &y, "Thời gian xử lý GPU", s, C_TEXT);
    snprintf(s, sizeof s, "%d ms, hụt %u lần", audio_ms_now, underruns_now); row(x, &y, "Âm thanh (hàng đợi)", s, C_TEXT);
    row(x, &y, "Màn hình ra", display_desc, C_TEXT);
    row(x, &y, "Khung game", scale_desc, C_TEXT);
    row(x, &y, "Tạo khung hình", "Tắt (game đã 60 FPS)", C_TEXT);
    snprintf(s, sizeof s, "%s · bản %s", perf_is_pro() ? "PS5 Pro" : "PS5", VSSMB_BUILD_ID);
    row(x, &y, "Máy / bản dựng", s, C_DIM);
    return 1;
}

static int draw_ram(void) {
    mem_snap s;
    static float hist[MEM_HIST];
    int n;
    double fmin, fmin_at;
    pthread_mutex_lock(&mem_lock);
    s = mem_now;
    n = free_count;
    for (int i = 0; i < n; i++) hist[i] = free_hist[(free_pos - n + i + MEM_HIST) % MEM_HIST];
    fmin = free_min_mib; fmin_at = free_min_at;
    pthread_mutex_unlock(&mem_lock);
    int low, crit;
    thresholds(&low, &crit);
    int x = 20, y = 20, w = 560;
    ui_fill_rounded(x, y, w, 690, 14, C_PANEL);
    ui_frame(x, y, w, 690, 2, RGBA(200, 76, 12, 220));
    x += 20; y += 14;
    ui_text(FONT_MEDIUM, x, y, C_TITLE, "RAM");
    ui_text_right(FONT_SMALL, x + 520, y + 6, C_DIM, "L3 + R3: ẩn bảng");
    y += 46;
    char v[160];
    if (!s.valid) { ui_text(FONT_SMALL, x, y, C_WARN, "Đang đọc số liệu bộ nhớ..."); return 1; }
    double total = s.direct_total / MIB, freem = s.direct_free / MIB, used = total - freem;
    uint32_t fcol = freem < crit ? C_BAD : freem < low ? C_WARN : C_GOOD;
    snprintf(v, sizeof v, "%s · %.0f MiB", perf_is_pro() ? "PS5 Pro" : "PS5", total); row(x, &y, "Máy · RAM trực tiếp", v, C_TEXT);
    snprintf(v, sizeof v, "%.0f MiB", freem); row(x, &y, "RAM trống", v, fcol);
    snprintf(v, sizeof v, "%.0f MiB · %u mảnh", s.largest / MIB, s.ranges); row(x, &y, "Khối trống lớn nhất", v, C_TEXT);
    snprintf(v, sizeof v, "%.0f MiB", s.flexible_free / MIB); row(x, &y, "RAM linh hoạt trống", v, C_TEXT);
    y += 6;
    ui_text(FONT_SMALL, x, y, C_TITLE, "Ai đang dùng RAM");
    y += 30;
    double heap_use = s.heap_in_use / MIB, heap_free = (s.heap_mapped > s.heap_in_use ? s.heap_mapped - s.heap_in_use : 0) / MIB;
    double vk = s.vk_bytes / MIB, other = used - heap_use - heap_free - vk;
    if (other < 0) other = 0;
    struct { const char *name; double mib; uint32_t col; } parts[4] = {
        { "Game + runtime (heap)", heap_use, RGBA(110, 200, 255, 255) },
        { "Heap đã giữ, chưa dùng", heap_free, RGBA(80, 120, 170, 255) },
        { "Vulkan (texture, bộ đệm)", vk, RGBA(255, 170, 70, 255) },
        { "Khác (driver, mã, hệ thống)", other, RGBA(170, 170, 170, 255) },
    };
    int bx = x, bw = 520;
    ui_fill(bx, y, bw, 18, RGBA(40, 40, 50, 255));
    for (int i = 0; i < 4; i++) {
        int pw = (int)(parts[i].mib / total * bw + 0.5);
        if (pw > 0) ui_fill(bx, y, pw, 18, parts[i].col);
        bx += pw;
    }
    y += 26;
    for (int i = 0; i < 4; i++) {
        ui_fill(x, y + 8, 14, 14, parts[i].col);
        snprintf(v, sizeof v, "%.1f MiB", parts[i].mib);
        ui_text(FONT_SMALL, x + 22, y, C_DIM, parts[i].name);
        ui_text_right(FONT_SMALL, x + 520, y, C_TEXT, v);
        y += 28;
    }
    y += 6;
    ui_text(FONT_SMALL, x, y, C_TITLE, "RAM trống 2 phút gần nhất");
    y += 30;
    float max = (float)total;
    ui_fill(x, y, 520, 90, RGBA(0, 0, 0, 120));
    ui_graph(x, y, 520, 90, hist, n, max, RGBA(110, 230, 120, 200));
    ui_marker(x, y, 520, 90, (float)low, max, C_WARN);
    ui_marker(x, y, 520, 90, (float)crit, max, C_BAD);
    y += 96;
    snprintf(v, sizeof v, "%.0f MiB (giây %.0f)", fmin, fmin_at); row(x, &y, "Đáy thấp nhất từ lúc mở", v, C_TEXT);
    snprintf(v, sizeof v, "thấp < %d · nguy hiểm < %d MiB", low, crit); row(x, &y, "Ngưỡng an toàn", v, C_DIM);
    row(x, &y, "Tự nhả RAM", freem < crit ? "Khẩn cấp" : freem < low ? "Thấp" : "Bình thường (game rất nhẹ)", fcol);
    snprintf(v, sizeof v, "Không dịch · cache %.0f KiB / 64 MiB", s.shader_cache_bytes / 1024.0);
    row(x, &y, "Shader", v, C_TEXT);
    return 1;
}

int perf_draw(int page) {
    switch (page) {
    case PERF_COMPACT: return draw_compact();
    case PERF_FPS: return draw_fps();
    case PERF_RAM: return draw_ram();
    default: return 0;
    }
}
