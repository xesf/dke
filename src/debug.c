/*
 * debug.c — the in-game debug panel (not in the original). See debug.h.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "libsys/common.h"
#include "libsys/system.h"
#include "libsys/graphics/font.h"
#include "state.h"
#include "debug.h"
#include "pause.h"
#include "screen_fx.h"
#include "inventory.h"
#include "levels/levels.h"

static i32 s_flag[DBG_COUNT];
static i32 s_init;
static i32 s_goto = -1;

static void flags_init(void) {
    if (s_init) return;
    s_init = 1;
    static const c8 *const env[DBG_COUNT] = {
        "DKE_ZONEDBG", NULL, NULL, NULL, "DKE_CHECKLIST", "DKE_FPS", "DKE_NOSHADOW", "DKE_NOTEX",
        "DKE_NOZ", "DKE_NOOBJ", "DKE_NOAUTOCAM", "DKE_UNLOCK" };
    for (i32 i = 0; i < DBG_COUNT; i++) s_flag[i] = env[i] && getenv(env[i]) ? 1 : 0;
}

i32 dbg_on(debug_flag_e f) {
    flags_init();
    return (f >= 0 && f < DBG_COUNT) ? s_flag[f] : 0;
}

i32 debug_take_goto(void) {
    i32 g = s_goto;
    s_goto = -1;
    return g;
}

/* ---- the panel ---------------------------------------------------------- */

enum { ROW_FLAGS = DBG_COUNT, ROW_GIVE = DBG_COUNT, ROW_GOTO, ROW_CLOSE, ROW_COUNT };

static const c8 *const LABEL[DBG_COUNT] = {
    "Floor, obstacles and names",
    "Script zones",
    "Collision circles",
    "Script state",
    "Story checklist",
    "Frames per second",
    "Hide shadows",
    "Hide textures",
    "No depth occlusion",
    "Hide objects",
    "Fixed camera (no auto switch)",
    "Free the hero (ignore script locks)",
};

/* The next room with a script, from `r` in direction `d` (1 or -1). */
static i32 room_step(i32 r, i32 d) {
    for (i32 k = 0; k < 100; k++) {
        r += d;
        if (r < 1) r = 99;
        if (r > 99) r = 1;
        if (lieu_level_entry(r)) return r;
    }
    return r;
}

static void darken(u32 *fb, i32 fw, i32 fh, i32 x0, i32 y0, i32 w, i32 h) {
    for (i32 y = y0; y < y0 + h && y < fh; y++)
        for (i32 x = x0; x < x0 + w && x < fw; x++) {
            if (x < 0 || y < 0) continue;
            u32 p = fb[y * fw + x];
            fb[y * fw + x] = 0xFF000000u | ((p >> 2) & 0x3F3F3F);
        }
}

void debug_draw_fps(i32 fps) {
    if (!state || !state->graphic.front_buffer) return;
    u32 *fb = state->graphic.front_buffer;
    i32 fw = state->graphic.width, fh = state->graphic.height;
    const i32 w = 64, h = 20, x0 = fw - w;
    for (i32 y = 0; y < h && y < fh; y++)
        for (i32 x = x0 < 0 ? 0 : x0; x < fw; x++) fb[y * fw + x] = 0xFF000000u;
    c8 s[16];
    snprintf(s, sizeof(s), "%d fps", fps);
    draw_text_at(font_handle, x0 + 6, 2, s, 0xFFFFFFFFu);
}

void debug_panel_run(void) {
    if (!state || !state->graphic.front_buffer) return;
    flags_init();
    system_t *sys = &state->system;
    u32 *fb = state->graphic.front_buffer;
    i32 fw = state->graphic.width, fh = state->graphic.height;
    u32 *under = (u32 *)malloc((size_t)fw * fh * 4);
    if (!under) return;
    memcpy(under, fb, (size_t)fw * fh * 4);

    game_time_freeze(0x7E);
    i32 sel = 0, room = state->current_level_id > 0 ? state->current_level_id : 1;
    c8 msg[64] = "";
    i32 prev[256];
    memcpy(prev, sys->actions, sizeof(prev));          /* keys held at open are not presses */
    u32 opened = ls_tick();
    while (!sys->quit) {
        ls_update_events(sys);
#define EDGE(k) (sys->actions[k] && !prev[k])
        i32 up = EDGE(38), dn = EDGE(40), lf = EDGE(37), rt = EDGE(39);
        i32 ok = EDGE(13) || EDGE(32);
        i32 close = EDGE(27) || EDGE(DBG_PANEL_KEY);
#undef EDGE
        memcpy(prev, sys->actions, sizeof(prev));
        if (getenv("DKE_FRAMES") && ls_tick() - opened > 1500) close = 1;   /* headless */
        if (up) sel = (sel + ROW_COUNT - 1) % ROW_COUNT;
        if (dn) sel = (sel + 1) % ROW_COUNT;
        if (sel == ROW_GOTO && (lf || rt)) room = room_step(room, rt ? 1 : -1);
        if (ok) {
            if (sel < ROW_FLAGS) s_flag[sel] = !s_flag[sel];
            else if (sel == ROW_GIVE) snprintf(msg, sizeof(msg), "%d items added: open the inventory", inv_give_all());
            else if (sel == ROW_GOTO) { s_goto = room; close = 1; }
            else if (sel == ROW_CLOSE) close = 1;
        }
        if (close) break;

        memcpy(fb, under, (size_t)fw * fh * 4);
        const i32 x0 = 120, y0 = 70, w = 400, lh = 18;
        darken(fb, fw, fh, x0, y0, w, 44 + ROW_COUNT * lh + 34);
        draw_text_at(font_handle, x0 + 14, y0 + 10, "DEBUG", 0xFFFFE060u);
        for (i32 r = 0; r < ROW_COUNT; r++) {
            c8 line[96];
            if (r < ROW_FLAGS) snprintf(line, sizeof(line), "[%c] %s", s_flag[r] ? 'x' : ' ', LABEL[r]);
            else if (r == ROW_GIVE) snprintf(line, sizeof(line), "Give every item");
            else if (r == ROW_GOTO) snprintf(line, sizeof(line), "Go to room  < %d >", room);
            else snprintf(line, sizeof(line), "Close");
            u32 col = r == sel ? 0xFF60FFFFu : 0xFFFFFFFFu;
            draw_text_at(font_handle, x0 + 14, y0 + 36 + r * lh, r == sel ? ">" : " ", col);
            draw_text_at(font_handle, x0 + 30, y0 + 36 + r * lh, line, col);
        }
        draw_text_at(font_handle, x0 + 14, y0 + 44 + ROW_COUNT * lh,
                     msg[0] ? msg : "Up/Down choose, Enter/A switch, Esc/B close", 0xFFB0B0B0u);
        fx_show();
        ls_delay(10);
    }
    memcpy(fb, under, (size_t)fw * fh * 4);
    free(under);
    game_time_thaw(1, 0x7E);
}
