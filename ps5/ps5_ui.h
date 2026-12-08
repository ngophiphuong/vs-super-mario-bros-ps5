/* ps5_ui.h - the frontend's UI canvas: a 1920x1080 premultiplied RGBA layer drawn by the CPU (menu, overlay,
   messages) and composed over the game by the GPU. No platform calls: it builds on the PC too (tests). */
#ifndef PS5_UI_H
#define PS5_UI_H
#include <stdint.h>
#include "ps5_font.h"

#define UI_W 1920
#define UI_H 1080

/* colours are 0xAARRGGBB, not premultiplied (the drawing functions premultiply) */
#define RGBA(r, g, b, a) ((uint32_t)(a) << 24 | (uint32_t)(r) << 16 | (uint32_t)(g) << 8 | (uint32_t)(b))

extern uint32_t ui_px[UI_W * UI_H];   /* byte order R, G, B, A in memory (VK_FORMAT_R8G8B8A8_UNORM), premultiplied */
extern int ui_dirty;                  /* changed since the last upload */
extern int ui_empty;                  /* nothing drawn: the GPU skips the layer */

void ui_clear(void);
void ui_fill(int x, int y, int w, int h, uint32_t argb);              /* blended */
void ui_fill_rounded(int x, int y, int w, int h, int r, uint32_t argb);
void ui_frame(int x, int y, int w, int h, int t, uint32_t argb);      /* outline t pixels thick */
void ui_hline(int x, int y, int w, uint32_t argb);
/* text (UTF-8) with its top-left corner at x, y; returns the width drawn */
int  ui_text(int font, int x, int y, uint32_t argb, const char *s);
int  ui_text_width(int font, const char *s);
int  ui_text_right(int font, int right_x, int y, uint32_t argb, const char *s);   /* right-aligned */
int  ui_text_center(int font, int cx, int y, uint32_t argb, const char *s);
/* text with a dark outline, readable over the game */
int  ui_text_shadow(int font, int x, int y, uint32_t argb, const char *s);
/* a graph of n values (oldest first) in a box, scaled to max; colour per value from col (may be NULL) */
void ui_graph(int x, int y, int w, int h, const float *v, int n, float max, uint32_t argb);
void ui_marker(int x, int y, int w, int h, float value, float max, uint32_t argb);   /* horizontal line at value */
/* RGBA (non-premultiplied, R G B A bytes) image scaled into a rectangle */
void ui_image(int x, int y, int w, int h, const uint8_t *rgba, int iw, int ih, int alpha);
#endif
