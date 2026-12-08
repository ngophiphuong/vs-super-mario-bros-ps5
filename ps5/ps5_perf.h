/* ps5_perf.h - frame timing, the 1 Hz memory watch (logs/mem.csv, perf.log) and the FPS / RAM overlay (L3 + R3) */
#ifndef PS5_PERF_H
#define PS5_PERF_H
#include <stdint.h>

enum { PERF_HIDDEN, PERF_COMPACT, PERF_FPS, PERF_RAM, PERF_PAGES };

typedef struct {
    uint64_t direct_total, direct_free, largest, flexible_free;
    unsigned ranges;
    uint64_t heap_mapped, heap_in_use, heap_peak;
    uint64_t vk_bytes;
    uint64_t shader_cache_bytes;
    int valid;
} mem_snap;

void perf_init(const char *data_dir);
/* one frame's times in ms: the whole frame (present to present), the game, drawing + submit, waiting for the display */
void perf_frame(double frame_ms, double emu_ms, double draw_ms, double wait_ms);
void perf_set_info(const char *display, const char *scale_desc, double gpu_ms, int audio_ms, unsigned underruns);
/* draws the page into the UI layer (top left); returns 1 when it drew something */
int  perf_draw(int page);
int  perf_is_pro(void);
void perf_snapshot(mem_snap *out);
void perf_shutdown(void);
#endif
