/* ps5_pad.c - the DualSense: buttons and sticks (libScePad), rumble from the game's sound queues, adaptive
   triggers by what the player is doing. Trigger effect layout and values: switch-ps5-port's dualsense_pad.cpp. */
#include "ps5_pad.h"
#include "ps5_app.h"
#include <stddef.h>
#include <string.h>

extern int32_t sceUserServiceInitialize(const void *params);
extern int32_t sceUserServiceGetInitialUser(int32_t *user_id);
extern int32_t scePadInit(void);
extern int32_t scePadOpen(int32_t user, int32_t type, int32_t index, const void *param);
extern int32_t scePadRead(int32_t handle, void *data, int32_t count);
extern int32_t scePadSetVibration(int32_t handle, const void *param);
extern int32_t scePadSetVibrationMode(int32_t handle, int32_t mode);
extern int32_t scePadSetLightBar(int32_t handle, const void *param);
extern int32_t scePadSetTriggerEffect(int32_t handle, const void *param);
extern int32_t scePadClose(int32_t handle);

typedef struct {
    uint32_t buttons;
    uint8_t lx, ly, rx, ry, l2, r2;
    uint8_t reserved[66];
    int32_t connected;
    uint64_t timestamp;
    uint8_t extension[16], connected_count, remaining[15];
} pad_sample;
_Static_assert(sizeof(pad_sample) == 120, "ScePadData size");
_Static_assert(offsetof(pad_sample, connected) == 0x4c, "ScePadData connected");

typedef struct { uint32_t mode; uint8_t pad[4]; uint8_t data[48]; } trig_cmd;
typedef struct { uint8_t mask; uint8_t pad[7]; trig_cmd cmd[2]; } trig_param;
_Static_assert(sizeof(trig_cmd) == 56 && sizeof(trig_param) == 120, "ScePadTriggerEffectParam");

static int32_t user = -1, handle = -1;
static pad_sample last;
static int trig_fails, rumble_fails;
static trig_cmd trig_sent[2];
static int trig_have_sent;
static uint8_t rum_sent[2];

/* rumble: short pulses, each frames long; the strongest of the live ones is sent */
typedef struct { uint8_t large, small; int frames; } pulse;
static pulse pulses[8];

int pad_init(void) {
    int32_t rc = sceUserServiceInitialize(NULL);
    if (rc < 0 && (uint32_t)rc != 0x80960003u) app_log("pad: sceUserServiceInitialize 0x%x", (unsigned)rc);
    rc = sceUserServiceGetInitialUser(&user);
    if (rc < 0) { app_log("pad: no initial user 0x%x", (unsigned)rc); return 0; }
    rc = scePadInit();
    if (rc < 0 && (uint32_t)rc != 0x80920001u) app_log("pad: scePadInit 0x%x", (unsigned)rc);
    handle = scePadOpen(user, 0, 0, NULL);
    if (handle < 0) { app_log("pad: scePadOpen 0x%x", (unsigned)handle); handle = -1; return 0; }
    scePadSetVibrationMode(handle, 1);
    const uint8_t red[4] = { 200, 20, 20, 0 };   /* Mario's red */
    scePadSetLightBar(handle, red);
    app_log("pad: user %d handle %d", user, handle);
    return 1;
}

uint32_t pad_read(pad_state *st) {
    memset(st, 0, sizeof *st);
    st->lx = st->ly = st->rx = st->ry = 128;
    if (handle < 0) return 0;
    pad_sample s[16];
    int n = scePadRead(handle, s, 16);
    if (n > 0 && n <= 16) last = s[n - 1];
    if (!last.connected || (last.buttons & 0x80000000u)) return 0;   /* disconnected, or the system has the pad */
    st->buttons = last.buttons & 0x7FFFFFFFu;
    st->lx = last.lx; st->ly = last.ly; st->rx = last.rx; st->ry = last.ry;
    st->l2 = last.l2; st->r2 = last.r2;
    st->connected = 1;
    return st->buttons;
}

/* ---- rumble ---- */
static void add_pulse(int large, int small, int frames) {
    if (cfg.rumble <= 0) return;
    static const int scale[4] = { 0, 55, 80, 100 };
    int k = scale[cfg.rumble > 3 ? 3 : cfg.rumble];
    large = large * k / 100; small = small * k / 100;
    int slot = 0;
    for (int i = 0; i < 8; i++) if (pulses[i].frames < pulses[slot].frames) slot = i;
    pulses[slot] = (pulse){ (uint8_t)(large > 255 ? 255 : large), (uint8_t)(small > 255 ? 255 : small), frames };
}

static void rumble_send(int off) {
    uint8_t want[2] = { 0, 0 };
    if (!off)
        for (int i = 0; i < 8; i++)
            if (pulses[i].frames > 0) {
                if (pulses[i].large > want[0]) want[0] = pulses[i].large;
                if (pulses[i].small > want[1]) want[1] = pulses[i].small;
                pulses[i].frames--;
            }
    if (handle < 0 || rumble_fails > 20 || memcmp(want, rum_sent, 2) == 0) return;
    if (scePadSetVibration(handle, want) < 0) { rumble_fails++; return; }
    memcpy(rum_sent, want, 2);
}

/* ---- adaptive triggers ---- */
static uint8_t clamp8(int v, int lo, int hi) { return (uint8_t)(v < lo ? lo : v > hi ? hi : v); }
static trig_cmd t_off(void) { trig_cmd c; memset(&c, 0, sizeof c); return c; }
static trig_cmd t_feedback(int pos, int strength) {
    trig_cmd c = t_off(); c.mode = 1; c.data[0] = clamp8(pos, 0, 9); c.data[1] = clamp8(strength, 1, 8); return c;
}
static trig_cmd t_weapon(int start, int end, int strength) {
    trig_cmd c = t_off(); c.mode = 2;
    c.data[0] = clamp8(start, 2, 7); c.data[1] = clamp8(end, start + 1, 8); c.data[2] = clamp8(strength, 1, 8); return c;
}
static trig_cmd t_vibration(int pos, int amp, int hz) {
    trig_cmd c = t_off(); c.mode = 3; c.data[0] = clamp8(pos, 0, 9); c.data[1] = clamp8(amp, 1, 8); c.data[2] = clamp8(hz, 1, 255); return c;
}

static void triggers_send(int context, int fire, int star) {
    trig_cmd want[2] = { t_off(), t_off() };
    if (cfg.triggers > 0 && context == PAD_CTX_PLAYING) {
        int k = cfg.triggers;             /* 1..3 */
        if (star) want[1] = t_vibration(2, 1 + k, 30);
        else if (fire) want[1] = t_weapon(2, 6, 2 + 2 * k);
        else want[1] = t_feedback(3, k);   /* R2 is the run button: a light resistance */
    }
    if (handle < 0 || trig_fails > 20) return;
    if (trig_have_sent && memcmp(want, trig_sent, sizeof want) == 0) return;
    trig_param p;
    memset(&p, 0, sizeof p);
    p.mask = 3;
    p.cmd[0] = want[0]; p.cmd[1] = want[1];
    if (scePadSetTriggerEffect(handle, &p) < 0) { trig_fails++; return; }
    memcpy(trig_sent, want, sizeof want);
    trig_have_sent = 1;
    app_log("pad: triggers context %d fire %d star %d", context, fire, star);
}

void pad_frame(const uint8_t *ram, int context) {
    if (context == PAD_CTX_PLAYING && ram) {
        /* the game's sound queues (Super Mario Bros.' engine, same addresses in VS.): what just happened */
        uint8_t sq1 = ram[0xFF], sq2 = ram[0xFE], noise = ram[0xFD], event = ram[0xFC];
        if (sq1 & 0x04) add_pulse(0, 170, 5);         /* stomp */
        if (sq1 & 0x08) add_pulse(0, 150, 4);         /* enemy hit (shell, fireball) */
        if (sq1 & 0x02) add_pulse(140, 0, 4);         /* bump a block */
        if (sq1 & 0x10) add_pulse(160, 60, 8);        /* pipe / hurt */
        if (sq1 & 0x40) add_pulse(110, 40, 20);       /* flagpole */
        if (noise & 0x01) add_pulse(210, 80, 6);      /* brick shatters */
        if (sq2 & 0x20) add_pulse(0, 200, 10);        /* power-up taken */
        if (sq2 & 0x40) add_pulse(0, 140, 8);         /* extra life */
        if (sq2 & 0x08) add_pulse(220, 60, 7);        /* blast (fireworks, cannon) */
        if (sq2 & 0x80) add_pulse(255, 120, 30);      /* Bowser falls */
        if (event & 0x01) add_pulse(255, 200, 24);    /* death */
    }
    int fire = ram && ram[0x0756] == 2;               /* PlayerStatus: fiery */
    int star = ram && ram[0x079F] != 0;               /* StarInvincibleTimer */
    rumble_send(context != PAD_CTX_PLAYING && context != PAD_CTX_ATTRACT);
    triggers_send(context, fire, star);
}

void pad_shutdown(void) {
    if (handle >= 0) {
        trig_param p;
        memset(&p, 0, sizeof p);
        p.mask = 3;
        scePadSetTriggerEffect(handle, &p);
        const uint8_t zero[2] = { 0, 0 };
        scePadSetVibration(handle, zero);
        scePadClose(handle);
    }
    handle = -1;
}
