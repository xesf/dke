/*
 * screenshot.c — the PrintScreen key.
 *
 * ls_save_pcx (0x47F990) writes the 8-bit screen and its palette. The port's
 * frame is 32-bit, so the file is a 24-bit PCX: same header, three 8-bit
 * planes, same run-length coding (ls_write_pcx_line 0x47FB70).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "screenshot.h"
#include "state.h"
#include "gamma.h"
#include "libsys/system.h"

extern state_t *state;

static void pcx_line(FILE *f, const u8 *p, i32 n) {
    for (i32 i = 0; i < n;) {
        i32 run = 1;
        while (run < 63 && i + run < n && p[i + run] == p[i]) run++;
        if (run > 1 || (p[i] & 0xC0) == 0xC0) fputc(0xC0 | run, f);
        fputc(p[i], f);
        i += run;
    }
}

static b8 save_pcx(const c8 *path, const u32 *px, i32 w, i32 h) {
    FILE *f = fopen(path, "wb");
    if (!f) return 0;
    i32 stride = (w + 1) & ~1;                     /* PCX lines are an even number of bytes */
    u8 hd[128] = { 10, 5, 1, 8 };
    const i32 at[] = { 8, 10, 12, 14, 66, 68 };
    const i32 v[]  = { w - 1, h - 1, w, h, stride, 1 };
    for (i32 i = 0; i < 6; i++) { hd[at[i]] = (u8)v[i]; hd[at[i] + 1] = (u8)(v[i] >> 8); }
    hd[65] = 3;                                    /* planes */
    fwrite(hd, 1, sizeof(hd), f);
    u8 *line = (u8 *)calloc(1, (size_t)stride);
    for (i32 y = 0; line && y < h; y++)
        for (i32 c = 0; c < 3; c++) {              /* red is the low byte of a pixel */
            for (i32 x = 0; x < w; x++) line[x] = (u8)(px[y * w + x] >> (8 * c));
            pcx_line(f, line, stride);
        }
    b8 ok = line && !ferror(f);
    free(line);
    fclose(f);
    return ok;
}

void screenshot_tick(void) {
    static i32 prev;
    if (!state || !state->graphic.front_buffer) return;
    i32 k = state->system.actions[44] != 0;
    b8 press = k && !prev;
    prev = k;
    if (!press) return;
    c8 path[600];
    const c8 *base = state->game_path ? state->game_path : "";
    size_t bl = strlen(base);
    const c8 *sep = bl && base[bl - 1] != '/' && base[bl - 1] != '\\' ? "/" : "";
    for (i32 i = 0; i < 100000; i++) {
        snprintf(path, sizeof(path), "%s%sSC%05d.PCX", base, sep, i);
        FILE *f = fopen(path, "rb");
        if (!f) break;
        fclose(f);
    }
    i32 w = state->graphic.width, h = state->graphic.height;
    u32 *px = (u32 *)malloc((size_t)w * h * sizeof(u32));
    if (!px) return;
    gamma_copy_pixels(px, state->graphic.front_buffer, w * h);
    print("screenshot: %s %s\n", path, save_pcx(path, px, w, h) ? "written" : "FAILED");
    free(px);
}
