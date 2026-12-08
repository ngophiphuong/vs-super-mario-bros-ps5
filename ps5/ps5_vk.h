/* ps5_vk.h - the picture on the PS5's display: Mesa RADV (libvulkan_radeon.ps5.a) through VK_KHR_display, one
   pipeline that draws the game texture, the backdrop and the UI layer (shaders/present.*). */
#ifndef PS5_VK_H
#define PS5_VK_H
#include <stdint.h>

typedef struct {
    float dst[4];       /* game rectangle in output pixels x, y, w, h */
    float src[4];       /* the part of the game texture shown, texels x, y, w, h */
    float strength;     /* effect strength */
    float back_dim;     /* backdrop brightness 0..1 */
    int   filter_mode;  /* 0 nearest, 1 linear, 2 sharp */
    int   fx;           /* 0 none, 1 scanlines, 2 CRT, 3 CRT curved */
    int   back_on;      /* draw the backdrop beside the game */
} vkp_params;

#define VKP_GAME_W 512  /* the game texture: the widescreen canvas (WS_W x WS_H) at most */
#define VKP_GAME_H 240

/* want_h: 2160 / 1440 / 1080, 0 = the largest of those the display offers at 60 Hz. 1 on success. */
int  vkp_init(int want_h);
void vkp_output(int *w, int *h, double *hz);
const char *vkp_describe(void);          /* "AMD ... | 3840x2160 @ 59.94 Hz | B8G8R8A8_UNORM" */
/* one frame: uploads the game picture (gw x gh RGBA8, top-left in the texture) and, when ui_dirty, the UI layer,
   draws and presents (FIFO: waits for the display). 1 on success. */
int  vkp_frame(const uint32_t *game_rgba, int gw, int gh, const vkp_params *p, int ui_on);
void vkp_set_backdrop(const uint8_t *rgba, int w, int h);   /* any size up to 1920x1080 */
void vkp_shutdown(void);
uint64_t vkp_device_bytes(void);         /* memory the frontend allocated through Vulkan */
double vkp_gpu_ms(void);                 /* GPU time of the last finished frame */
#endif
