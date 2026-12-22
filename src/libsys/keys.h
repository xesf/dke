#ifndef LIBSYS_KEYS_H
#define LIBSYS_KEYS_H

/*
 * keys.h — keyboard and mouse buttons for the desktop platforms that report
 * Windows virtual keys (windows.c) or are translated to them (linux.c).
 *
 * system_t.actions is indexed by VK code, with a few codes of the port's own,
 * as macos.m sets them: letters also set their lower-case code for the ones
 * the game reads that way (WASD, I...), F2 / F3 are 121 / 122 (save / load),
 * F12 and PrintScreen are 44 (screenshot), [ and ] are 91 / 93.
 */

#include "system.h"

/* A tap shorter than this is held this long: some screens read the events
 * twice in a frame, and a press and release in one read would cancel out. */
#define KEYS_MIN_MS 40

typedef struct {
    u8  down[256];       /* codes the keyboard holds, for keys_release_all */
    u8  up[256];         /* released, still held for KEYS_MIN_MS */
    u32 at[256];         /* time of the press */
    u8  mouse_up[3];
    u32 mouse_at[3];
} keys_t;

static inline void keys_put(system_t *s, keys_t *k, i32 code, i32 on) {
    if (on && !k->down[code]) k->at[code] = ls_tick();
    k->up[code] = !on && k->down[code] && ls_tick() - k->at[code] < KEYS_MIN_MS;
    k->down[code] = (u8)on;
    if (!k->up[code]) s->actions[code] = on;
}

static inline void keys_event(system_t *s, keys_t *k, i32 vk, i32 on) {
    on = on != 0;
    if (vk >= 'A' && vk <= 'Z') {
        keys_put(s, k, vk, on);
        switch (vk) {
            case 'W': case 'A': case 'S': case 'D': case 'Q':
            case 'E': case 'R': case 'T': case 'L': case 'I':
                keys_put(s, k, vk + 32, on);
        }
        return;
    }
    switch (vk) {
        case 113: vk = 121; break;                 /* F2: save */
        case 114: vk = 122; break;                 /* F3: load */
        case 123: vk = 44;  break;                 /* F12: screenshot */
        case 219: vk = 91;  break;                 /* [ */
        case 221: vk = 93;  break;                 /* ] */
        case 8: case 9: case 13: case 27: case 32: /* Backspace Tab Enter Esc Space */
        case 16: case 17: case 18:                 /* Shift Ctrl Alt */
        case 33: case 34:                          /* Page Up / Down */
        case 37: case 38: case 39: case 40:        /* arrows */
        case 44: case 112: case 192: case 226:     /* PrintScreen F1 ` < */
            break;
        default:
            if (vk < '0' || vk > '9') return;
    }
    keys_put(s, k, vk, on);
}

/* The window lost the keyboard: no release will come. */
static inline void keys_release_all(system_t *s, keys_t *k) {
    for (i32 i = 0; i < 256; i++) if (k->down[i]) keys_put(s, k, i, 0);
}

static inline i32 *keys_mouse_ptr(system_t *s, i32 b) {
    return b == 0 ? &s->mouse_left : b == 1 ? &s->mouse_right : &s->mouse_middle;
}

/* b: 0 left, 1 right, 2 middle. 2 = pressed this frame, 1 = held. */
static inline void keys_mouse(system_t *s, keys_t *k, i32 b, i32 on) {
    if (on) { *keys_mouse_ptr(s, b) = 2; k->mouse_at[b] = ls_tick(); k->mouse_up[b] = 0; }
    else k->mouse_up[b] = 1;
}

/* Once per read of the events, before them. */
static inline void keys_frame(system_t *s, keys_t *k) {
    u32 now = ls_tick();
    for (i32 i = 0; i < 256; i++)
        if (k->up[i] && now - k->at[i] >= KEYS_MIN_MS) { s->actions[i] = 0; k->up[i] = 0; }
    for (i32 b = 0; b < 3; b++) {
        i32 *m = keys_mouse_ptr(s, b);
        if (*m == 2) *m = 1;
        if (k->mouse_up[b] && now - k->mouse_at[b] >= KEYS_MIN_MS) { *m = 0; k->mouse_up[b] = 0; }
    }
}

/* The frame is stored red first (0xAABBGGRR); a DIB and most X visuals want
 * blue first. */
static inline void pixels_swap_rb(u32 *px, i32 n) {
    for (i32 i = 0; i < n; i++) {
        u32 p = px[i];
        px[i] = (p & 0xFF00FF00u) | ((p & 0xFFu) << 16) | ((p >> 16) & 0xFFu);
    }
}

#endif /* LIBSYS_KEYS_H */
