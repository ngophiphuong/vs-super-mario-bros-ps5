/* ps5_font.h - the baked fonts (ps5_font.c, from tools/make_font.py) */
#ifndef PS5_FONT_H
#define PS5_FONT_H
#include <stdint.h>

enum { FONT_SMALL, FONT_MEDIUM, FONT_LARGE, FONT_COUNT };

typedef struct {
    uint32_t cp;            /* Unicode code point (button icons: PlayStation-Icon-Font's U+E900..) */
    uint16_t x, y, w, h;    /* in the atlas */
    int16_t  xoff, yoff;    /* from the pen position, y from the top of the line */
    int16_t  advance;
} font_glyph;

typedef struct {
    int px, ascent, descent, line_height, count;
    const font_glyph *glyphs;   /* sorted by cp */
} font_face;

extern const int font_atlas_w, font_atlas_h;
extern const unsigned char font_atlas[];
extern const font_face font_faces[FONT_COUNT];

/* the PS button icons (PlayStation-Icon-Font, outline style), as UTF-8 to put in strings */
#define ICON_TRIANGLE "\xEE\xA4\x80"   /* U+E900 */
#define ICON_CIRCLE   "\xEE\xA4\x81"   /* U+E901 */
#define ICON_CROSS    "\xEE\xA4\x82"   /* U+E902 */
#define ICON_SQUARE   "\xEE\xA4\x83"   /* U+E903 */
#define ICON_TOUCHPAD "\xEE\xA4\x84"   /* U+E904 */
#define ICON_OPTIONS  "\xEE\xA4\x85"   /* U+E905 */
#define ICON_L1       "\xEE\xA4\x86"
#define ICON_R1       "\xEE\xA4\x87"
#define ICON_L2       "\xEE\xA4\x88"
#define ICON_R2       "\xEE\xA4\x89"
#define ICON_L3       "\xEE\xA4\x8A"
#define ICON_R3       "\xEE\xA4\x8B"
#define ICON_LSTICK   "\xEE\xA4\x8C"
#define ICON_RSTICK   "\xEE\xA4\x8D"
#define ICON_DPAD     "\xEE\xA4\x8E"
#define ICON_DPAD_UPDOWN "\xEE\xA4\x8E"
#endif
