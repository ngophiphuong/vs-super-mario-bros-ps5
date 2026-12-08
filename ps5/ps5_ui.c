/* ps5_ui.c - CPU drawing into the UI layer (see ps5_ui.h) */
#include "ps5_ui.h"
#include <string.h>

uint32_t ui_px[UI_W * UI_H];
int ui_dirty = 1, ui_empty = 1;

/* premultiplied pixel in memory order R, G, B, A (little-endian word 0xAABBGGRR) */
static inline uint32_t premul(uint32_t argb, unsigned cov) {
    unsigned a = (argb >> 24) * cov / 255;
    unsigned r = ((argb >> 16) & 255) * a / 255, g = ((argb >> 8) & 255) * a / 255, b = (argb & 255) * a / 255;
    return a << 24 | b << 16 | g << 8 | r;
}

static inline void blend(uint32_t *d, uint32_t s) {
    unsigned sa = s >> 24;
    if (sa == 255) { *d = s; return; }
    if (sa == 0 && (s & 0xFFFFFF) == 0) return;
    uint32_t v = *d, inv = 255 - sa;
    unsigned r = (s & 255) + (v & 255) * inv / 255;
    unsigned g = ((s >> 8) & 255) + ((v >> 8) & 255) * inv / 255;
    unsigned b = ((s >> 16) & 255) + ((v >> 16) & 255) * inv / 255;
    unsigned a = sa + (v >> 24) * inv / 255;
    *d = (a > 255 ? 255 : a) << 24 | (b > 255 ? 255 : b) << 16 | (g > 255 ? 255 : g) << 8 | (r > 255 ? 255 : r);
}

void ui_clear(void) {
    if (!ui_empty) memset(ui_px, 0, sizeof ui_px);
    ui_empty = 1;
    ui_dirty = 1;
}

static void touched(void) { ui_empty = 0; ui_dirty = 1; }

void ui_fill(int x, int y, int w, int h, uint32_t argb) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > UI_W) w = UI_W - x;
    if (y + h > UI_H) h = UI_H - y;
    if (w <= 0 || h <= 0) return;
    uint32_t s = premul(argb, 255);
    for (int j = 0; j < h; j++) {
        uint32_t *row = ui_px + (size_t)(y + j) * UI_W + x;
        for (int i = 0; i < w; i++) blend(row + i, s);
    }
    touched();
}

void ui_fill_rounded(int x, int y, int w, int h, int r, uint32_t argb) {
    if (r * 2 > h) r = h / 2;
    if (r * 2 > w) r = w / 2;
    if (r <= 0) { ui_fill(x, y, w, h, argb); return; }
    ui_fill(x, y + r, w, h - 2 * r, argb);
    for (int j = 0; j < r; j++) {
        /* the row's inset from the corner circle, with a soft edge */
        double dy = r - j - 0.5;
        double dx = r - __builtin_sqrt((double)r * r - dy * dy);
        int in = (int)dx;
        double frac = dx - in;
        for (int k = 0; k < 2; k++) {
            int yy = k ? y + h - 1 - j : y + j;
            if (yy < 0 || yy >= UI_H) continue;
            ui_fill(x + in + 1, yy, w - 2 * in - 2, 1, argb);
            uint32_t edge = (argb & 0xFFFFFF) | (uint32_t)((argb >> 24) * (1.0 - frac)) << 24;
            ui_fill(x + in, yy, 1, 1, edge);
            ui_fill(x + w - in - 1, yy, 1, 1, edge);
        }
    }
}

void ui_frame(int x, int y, int w, int h, int t, uint32_t argb) {
    ui_fill(x, y, w, t, argb);
    ui_fill(x, y + h - t, w, t, argb);
    ui_fill(x, y + t, t, h - 2 * t, argb);
    ui_fill(x + w - t, y + t, t, h - 2 * t, argb);
}

void ui_hline(int x, int y, int w, uint32_t argb) { ui_fill(x, y, w, 1, argb); }

static uint32_t utf8_next(const char **ps) {
    const unsigned char *s = (const unsigned char *)*ps;
    uint32_t c = s[0];
    int n = 0;
    if (c < 0x80) n = 0;
    else if ((c & 0xE0) == 0xC0) { c &= 0x1F; n = 1; }
    else if ((c & 0xF0) == 0xE0) { c &= 0x0F; n = 2; }
    else if ((c & 0xF8) == 0xF0) { c &= 0x07; n = 3; }
    else { *ps += 1; return '?'; }
    for (int i = 1; i <= n; i++) {
        if ((s[i] & 0xC0) != 0x80) { *ps += i; return '?'; }
        c = c << 6 | (s[i] & 0x3F);
    }
    *ps += n + 1;
    return c;
}

static const font_glyph *glyph(const font_face *f, uint32_t cp) {
    int lo = 0, hi = f->count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (f->glyphs[mid].cp == cp) return &f->glyphs[mid];
        if (f->glyphs[mid].cp < cp) lo = mid + 1; else hi = mid - 1;
    }
    return cp == '?' ? NULL : glyph(f, '?');
}

int ui_text_width(int font, const char *s) {
    const font_face *f = &font_faces[font];
    int w = 0;
    while (s && *s) {
        uint32_t cp = utf8_next(&s);
        if (cp == '\n') break;
        const font_glyph *g = glyph(f, cp);
        if (g) w += g->advance;
    }
    return w;
}

static int draw_text(int font, int x, int y, uint32_t argb, const char *s) {
    const font_face *f = &font_faces[font];
    int pen = x;
    unsigned ca = argb >> 24;
    while (s && *s) {
        uint32_t cp = utf8_next(&s);
        if (cp == '\n') break;
        const font_glyph *g = glyph(f, cp);
        if (!g) continue;
        int gx = pen + g->xoff, gy = y + g->yoff;
        for (int j = 0; j < g->h; j++) {
            int yy = gy + j;
            if (yy < 0 || yy >= UI_H) continue;
            const unsigned char *src = font_atlas + (size_t)(g->y + j) * font_atlas_w + g->x;
            uint32_t *row = ui_px + (size_t)yy * UI_W;
            for (int i = 0; i < g->w; i++) {
                int xx = gx + i;
                unsigned c = src[i];
                if (!c || xx < 0 || xx >= UI_W) continue;
                blend(row + xx, premul((argb & 0xFFFFFF) | (uint32_t)ca << 24, c));
            }
        }
        pen += g->advance;
    }
    touched();
    return pen - x;
}

int ui_text(int font, int x, int y, uint32_t argb, const char *s) { return draw_text(font, x, y, argb, s); }

int ui_text_right(int font, int right_x, int y, uint32_t argb, const char *s) {
    int w = ui_text_width(font, s);
    return draw_text(font, right_x - w, y, argb, s);
}

int ui_text_center(int font, int cx, int y, uint32_t argb, const char *s) {
    int w = ui_text_width(font, s);
    return draw_text(font, cx - w / 2, y, argb, s);
}

int ui_text_shadow(int font, int x, int y, uint32_t argb, const char *s) {
    uint32_t sh = (argb & 0xFF000000u) / 255 * 200 & 0xFF000000u;
    static const int d[8][2] = { {-2,0},{2,0},{0,-2},{0,2},{-1,-1},{1,1},{-1,1},{1,-1} };
    for (int i = 0; i < 8; i++) draw_text(font, x + d[i][0], y + d[i][1], sh, s);
    return draw_text(font, x, y, argb, s);
}

void ui_graph(int x, int y, int w, int h, const float *v, int n, float max, uint32_t argb) {
    if (n <= 0 || max <= 0) return;
    float bw = (float)w / n;
    for (int i = 0; i < n; i++) {
        float t = v[i] / max;
        if (t > 1) t = 1;
        if (t < 0) t = 0;
        int bh = (int)(t * h + 0.5f);
        int bx = x + (int)(i * bw), bx2 = x + (int)((i + 1) * bw);
        if (bh > 0) ui_fill(bx, y + h - bh, bx2 - bx > 0 ? bx2 - bx : 1, bh, argb);
    }
}

void ui_marker(int x, int y, int w, int h, float value, float max, uint32_t argb) {
    if (max <= 0) return;
    float t = value / max;
    if (t < 0 || t > 1) return;
    ui_hline(x, y + h - (int)(t * h + 0.5f), w, argb);
}

void ui_image(int x, int y, int w, int h, const uint8_t *rgba, int iw, int ih, int alpha) {
    for (int j = 0; j < h; j++) {
        int yy = y + j;
        if (yy < 0 || yy >= UI_H) continue;
        const uint8_t *srow = rgba + (size_t)(j * ih / h) * iw * 4;
        uint32_t *row = ui_px + (size_t)yy * UI_W;
        for (int i = 0; i < w; i++) {
            int xx = x + i;
            if (xx < 0 || xx >= UI_W) continue;
            const uint8_t *p = srow + (size_t)(i * iw / w) * 4;
            unsigned a = p[3] * (unsigned)alpha / 255;
            if (!a) continue;
            uint32_t s = (uint32_t)a << 24 | (uint32_t)(p[2] * a / 255) << 16 | (uint32_t)(p[1] * a / 255) << 8 | (p[0] * a / 255);
            blend(row + xx, s);
        }
    }
    touched();
}
