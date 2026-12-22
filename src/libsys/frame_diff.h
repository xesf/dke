#ifndef LIBSYS_FRAME_DIFF_H
#define LIBSYS_FRAME_DIFF_H

/*
 * frame_diff.h — the shown frame, brought up to date where it changed.
 *
 * Most of a frame is the still backdrop. The slow platforms (Windows 95/98,
 * MS-DOS, PSP) compare each row with the last frame and run the colour
 * correction (envfx.h, gamma.h) only on the pixels that differ, and their own
 * conversion from the first to the last of them. The result is what the whole passes give.
 */

#include <stdlib.h>
#include <string.h>

#include "common.h"
#include "gamma.h"
#include "envfx.h"

#define FRAME_MAX_H 480

typedef struct {
    u32 *last;                      /* the engine's frame, before correction */
    u32  stamp;                     /* gamma_stamp() it was corrected with */
    b8   valid;
    i16  x0[FRAME_MAX_H], x1[FRAME_MAX_H];      /* columns to redraw; x0 > x1: none */
} frame_diff_t;

static void frame_diff_update(frame_diff_t *d, u32 *shown, const u32 *front, i32 w, i32 h) {
    u32 stamp = gamma_stamp();
    b8 fx = envfx_active();         /* tints, flashes and waves move the whole frame */
    i32 y, n = w * h;
    if (!d->last) { d->last = (u32 *)malloc((size_t)n * sizeof(u32)); d->valid = 0; }
    if (!d->last || !d->valid || fx || stamp != d->stamp) {
        memcpy(shown, front, (size_t)n * sizeof(u32));
        if (d->last) memcpy(d->last, front, (size_t)n * sizeof(u32));
        envfx_apply_pixels(shown, n);
        gamma_apply_pixels(shown, n);
        for (y = 0; y < h; y++) { d->x0[y] = 0; d->x1[y] = (i16)(w - 1); }
        d->stamp = stamp;
        d->valid = !fx;
        return;
    }
    for (y = 0; y < h; y++) {
        const u32 *f = front + y * w;
        u32 *l = d->last + y * w;
        i32 a = 0, b = w - 1;
        d->x0[y] = 1;
        d->x1[y] = 0;
        if (memcmp(f, l, (size_t)w * sizeof(u32)) == 0) continue;
        while (f[a] == l[a]) a++;
        while (f[b] == l[b]) b--;
        d->x0[y] = (i16)a;
        d->x1[y] = (i16)b;
        gamma_apply_changed(shown + y * w + a, l + a, f + a, b - a + 1);
    }
}

#endif /* LIBSYS_FRAME_DIFF_H */
