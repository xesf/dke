/*
 * pad.c — the gamepad layout shared by the Android and Vita backends (see
 * pad.h for the layout).
 */

#include <string.h>

#include "pad.h"

extern i32 ui_back_is_esc(void);     /* pause.c: a menu or screen has the input */
extern i32 player_in_stance(void);   /* combat_player.c: the weapon is drawn */
extern i32 player_stick_steer(float sx, float sy);   /* combat_player.c */
extern void player_stick_toggle(void);
#include "gamecfg.h"                 /* g_gamecfg.stick_move */

enum { VK_TAB = 9, VK_ENTER = 13, VK_SHIFT = 0x10, VK_CTRL = 0x11, VK_ESC = 27, VK_SPACE = 32,
       VK_LEFT = 37, VK_UP = 38, VK_RIGHT = 39, VK_DOWN = 40, VK_C = 0x43, VK_P = 80,
       VK_I = 105, VK_BACKQUOTE = 192 };

#define STICK_DEAD   0.4f    /* left stick: a direction */
#define STICK_RUN    0.9f    /* left stick pushed forward this far: run */
#define STICK_KEEP   0.75f   /* once running (or walking), steering keeps it
                                down to this push (run) / any forward (walk) */
#define FLICK        0.6f    /* right stick: a strike */
#define POINTER_DEAD 0.15f

static u8  s_prev[PAD_BUTTONS];
static u8  s_out[256];
static i32 s_latch[PAD_BUTTONS][2];   /* keys a button chose at its press */
static i32 s_select_chord;            /* Start was pressed while Select was held */
static float s_cur_x = -1, s_cur_y;
static u32 s_last_ms;
static i32 s_run, s_fwd;              /* the stick ran / walked forward last frame */

/* The keys a face button sends, chosen at the press: with L1 or R1 held it
 * is a hotkey item (L1: 1-4, R1: 5-8), else its own key. */
static void face_keys(const pad_t *p, i32 button, i32 menu, i32 *k) {
    k[0] = k[1] = 0;
    if (p->b[PAD_L1] || p->b[PAD_R1]) {
        k[0] = '1' + (p->b[PAD_L1] ? 0 : 4) + (button - PAD_SOUTH);
        return;
    }
    switch (button) {
    case PAD_SOUTH: k[0] = VK_SPACE; k[1] = VK_ENTER; break;
    case PAD_EAST:  k[0] = menu ? VK_ESC : VK_C; break;
    case PAD_WEST:  k[0] = VK_TAB; break;
    case PAD_NORTH: k[0] = VK_I; break;
    }
}

static void pointer(system_t *s, const pad_t *p, u32 dt) {
    /* Up to 640 px/s, with a squared response for fine aiming. */
    if (!dt || p->rx * p->rx + p->ry * p->ry <= POINTER_DEAD * POINTER_DEAD) {
        s_cur_x = -1;                 /* follow the touch pointer when the stick rests */
        return;
    }
    if (s_cur_x < 0) { s_cur_x = (float)s->motion_x; s_cur_y = (float)s->motion_y; }
    float sx = p->rx * (p->rx < 0 ? -p->rx : p->rx), sy = p->ry * (p->ry < 0 ? -p->ry : p->ry);
    s_cur_x += sx * 0.64f * (float)dt;
    s_cur_y += sy * 0.64f * (float)dt;
    if (s_cur_x < 0) s_cur_x = 0;
    if (s_cur_y < 0) s_cur_y = 0;
    if (s_cur_x > s->width - 1) s_cur_x = (float)(s->width - 1);
    if (s_cur_y > s->height - 1) s_cur_y = (float)(s->height - 1);
    s->motion_x = (i32)s_cur_x;
    s->motion_y = (i32)s_cur_y;
}

void pad_update(system_t *s, const pad_t *p, u32 now_ms) {
    u8 out[256];
    memset(out, 0, sizeof(out));
    const i32 menu = ui_back_is_esc();
    const i32 stance = !menu && player_in_stance();
    u32 dt = s_last_ms ? now_ms - s_last_ms : 0;
    s_last_ms = now_ms;
    if (dt > 100) dt = 100;

#define PRESSED(x)  (p->b[x] && !s_prev[x])
#define RELEASED(x) (!p->b[x] && s_prev[x])

    /* Face buttons and Start keep the keys chosen at their press. */
    for (i32 b = PAD_SOUTH; b <= PAD_NORTH; b++)
        if (PRESSED(b)) face_keys(p, b, menu, s_latch[b]);
    if (PRESSED(PAD_START)) {
        s_latch[PAD_START][0] = p->b[PAD_SELECT] ? VK_BACKQUOTE : VK_ESC;
        if (p->b[PAD_SELECT]) s_select_chord = 1;
    }
    for (i32 b = 0; b < PAD_BUTTONS; b++) {
        if (!p->b[b]) { s_latch[b][0] = s_latch[b][1] = 0; continue; }
        if (s_latch[b][0]) out[s_latch[b][0]] = 1;
        if (s_latch[b][1]) out[s_latch[b][1]] = 1;
    }
    /* Select pauses when released, unless it was half of Select + Start. */
    if (RELEASED(PAD_SELECT)) {
        if (!s_select_chord) out[VK_P] = 1;   /* one frame */
        s_select_chord = 0;
    }

    if (p->b[PAD_L2]) out[VK_SHIFT] = 1;
    if (p->b[PAD_R2]) out[VK_CTRL] = 1;

    /* L3, or Select + L2 (the Vita has no stick press), switches the left
     * stick between tank and screen-relative movement. */
    if (PRESSED(PAD_L2) && p->b[PAD_SELECT]) {
        s_select_chord = 1;
        if (!menu) player_stick_toggle();
    }
    if (PRESSED(PAD_L3) && !menu) player_stick_toggle();

    /* Left stick and D-pad: the arrows. The stick pushed straight forward
     * all the way runs (Shift), out of combat and menus.
     * Screen-relative (stick_move): out of combat and menus the stick goes
     * to player_stick_steer, which says whether to walk or turn. */
    const float m2 = p->lx * p->lx + p->ly * p->ly;
    const i32 full = m2 > (s_run ? STICK_KEEP * STICK_KEEP : STICK_RUN * STICK_RUN);
    i32 sl = p->lx < -STICK_DEAD, sr = p->lx > STICK_DEAD;
    i32 su = p->ly < -STICK_DEAD || (s_fwd && p->ly < -0.15f), sd = p->ly > STICK_DEAD;
    i32 run = 0;
    if (g_gamecfg.stick_move && !menu && !stance) {
        const i32 r = player_stick_steer(m2 > STICK_DEAD * STICK_DEAD ? p->lx : 0,
                                         m2 > STICK_DEAD * STICK_DEAD ? p->ly : 0);
        sl = r == 2; sr = r == 3; sd = 0;
        su = r == 1;
        run = r == 1 && full;
    } else {
        player_stick_steer(0, 0);
        /* Tank: a full push that points forward runs, and the run (or
         * walk) carries on while the stick swings to the side to turn. */
        run = !g_gamecfg.stick_move && !menu && !stance && su && full &&
              (s_run || (!sl && !sr));
    }
    s_fwd = su && !menu && !stance;
    s_run = run;
    if (run) out[VK_SHIFT] = 1;
    if (p->b[PAD_LEFT] || sl)  out[VK_LEFT] = 1;
    if (p->b[PAD_RIGHT] || sr) out[VK_RIGHT] = 1;
    if (p->b[PAD_UP] || su)    out[VK_UP] = 1;
    if (p->b[PAD_DOWN] || sd)  out[VK_DOWN] = 1;

    /* Right stick: strikes with the weapon drawn, else the pointer. */
    if (stance) {
        float ax = p->rx < 0 ? -p->rx : p->rx, ay = p->ry < 0 ? -p->ry : p->ry;
        if (ax > FLICK || ay > FLICK) {
            out[VK_CTRL] = 1;
            if (ay >= ax) out[p->ry < 0 ? VK_UP : VK_DOWN] = 1;
            else          out[p->rx < 0 ? VK_LEFT : VK_RIGHT] = 1;
        }
        s_cur_x = -1;
    } else {
        pointer(s, p, dt);
    }

    /* R3: left click. The press edge (2) is turned into held (1) by the
     * platform at the next frame. */
    if (PRESSED(PAD_R3) && !s->mouse_left) s->mouse_left = 2;
    if (RELEASED(PAD_R3)) s->mouse_left = 0;

#undef PRESSED
#undef RELEASED

    for (i32 vk = 1; vk < 256; vk++)
        if (out[vk] != s_out[vk]) s->actions[vk] = out[vk];
    memcpy(s_out, out, sizeof(out));
    memcpy(s_prev, p->b, sizeof(s_prev));
}
