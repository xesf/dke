/*
 * view.c — the wide view (not in the original). See view.h.
 */
#include <stdlib.h>
#include <string.h>

#include "libsys/common.h"
#include "state.h"
#include "view.h"

static i32 s_wide = -1;

i32 view_output_width(i32 def) {
    const c8 *a = getenv("DKE_ASPECT");
    if (!a) return def;
    if (!strcmp(a, "16:9")) return 854;
    if (!strcmp(a, "16:10")) return 768;
    return VIEW_BASE_W;
}

i32 view_ox(void) {
    if (!state || state->graphic.width <= VIEW_BASE_W) return 0;
    return (state->graphic.width - VIEW_BASE_W) / 2;
}

i32 view_wide(void) {
    if (s_wide < 0) s_wide = getenv("DKE_LETTERBOX") ? 0 : 1;
    return s_wide && state && state->system.width > VIEW_BASE_W;
}

void view_toggle(void) {
    view_wide();
    s_wide = !s_wide;
    print("view: %s\n", s_wide ? "wide" : "4:3");
}

static void set_width(i32 w) {
    state->graphic.width = w;
    state->graphic.stride = w * state->graphic.bpp;
}

void view_scene_frame(void) {
    if (!state) return;
    i32 w = view_wide() ? state->system.width : VIEW_BASE_W;
    if (state->graphic.width != w) set_width(w);
}

void view_fixed_frame(void) {
    if (!state || state->graphic.width == VIEW_BASE_W) return;
    i32 w = state->graphic.width, h = state->graphic.height, ox = (w - VIEW_BASE_W) / 2;
    u32 *fb = state->graphic.front_buffer;
    if (fb)                                   /* rows move down in memory: never over what is still to read */
        for (i32 y = 0; y < h; y++)
            memmove(fb + (size_t)y * VIEW_BASE_W, fb + (size_t)y * w + ox, VIEW_BASE_W * sizeof(u32));
    set_width(VIEW_BASE_W);
}

i32 view_bar(void) {
    if (!state || state->graphic.width >= state->system.width) return 0;
    return (state->system.width - state->graphic.width) / 2;
}
