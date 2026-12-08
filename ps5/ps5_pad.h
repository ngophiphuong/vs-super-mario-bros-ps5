/* ps5_pad.h - DualSense input, rumble and adaptive triggers */
#ifndef PS5_PAD_H
#define PS5_PAD_H
#include <stdint.h>

typedef struct {
    uint32_t buttons;               /* BTN_* (ps5_app.h) */
    uint8_t lx, ly, rx, ry, l2, r2; /* 0..255, sticks centred at 128 */
    int connected;
} pad_state;

enum { PAD_CTX_MENU = 0, PAD_CTX_ATTRACT = 1, PAD_CTX_PLAYING = 2 };

int  pad_init(void);
uint32_t pad_read(pad_state *st);
/* once per frame after the game ran: rumble from what happened, trigger effects for the context */
void pad_frame(const uint8_t *ram, int context);
void pad_shutdown(void);
#endif
