/*
 * extension.h — picture for the side bands of the wide view (not in the
 * original; docs/widescreen.md).
 *
 * extension.pak (in the game folder, or DKE_EXTENSION) holds, for some
 * camera shots, the strips left and right of the 640 x 480 picture: palette
 * indices in the shot's palette and depth on its Z picture's scale. A shot
 * without strips keeps black bands.
 */
#ifndef EXTENSION_H
#define EXTENSION_H

#include "libsys/common.h"

/* The strips of a camera shot, or none: level, light ('L', 'N', ...),
 * camera. */
void ext_select(i32 level, c8 light, i32 camera);

/* The bands of a wide frame (x < view_ox(), x >= view_ox() + 640) from the
 * selected strips through `pal`. Returns 0, drawing nothing, when there
 * are none. */
i32 ext_draw(u32 *fb, i32 fw, i32 fh, const u8 *pal);

/* Depth at frame x, y in a band (the Z picture's scale, 0 = hides
 * nothing): 0 without strips or inside the picture. */
i32 ext_depth(i32 x, i32 y);

#endif
