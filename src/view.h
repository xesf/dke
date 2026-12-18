/*
 * view.h — the wide view (not in the original).
 *
 * The original draws 640 x 480. The output here is 480 lines high and as
 * wide as the aspect chosen at start (DKE_ASPECT, or the platform's
 * default):
 *
 *   4:3    640 x 480
 *   16:10  768 x 480
 *   16:9   854 x 480
 *
 * The frame the game draws into (state->graphic.width) is either the
 * output's width, while a room is played in the wide view, or 640: the
 * menus, the inventory and the other full screens, the movies, and the
 * 4:3 view (F6 switches between the views at any time). fx_present puts a
 * 640 frame in the middle of a wider output, with black bars.
 *
 * In a wide frame the room's 640 x 480 pictures (the backdrop, its depth
 * Z, its light map L) sit at x = view_ox(): every lookup into them takes
 * the screen x less view_ox(), and the side bands have no picture yet
 * (black, nothing hides the actors there). See docs/widescreen.md.
 */
#ifndef VIEW_H
#define VIEW_H

#include "libsys/common.h"

#define VIEW_BASE_W 640
#define VIEW_MAX_W  854

/* The output's width, from DKE_ASPECT ("4:3", "16:10", "16:9") or `def`. */
i32 view_output_width(i32 def);

/* Left edge of the room's 640-wide pictures in the current frame:
 * (frame width - 640) / 2, 0 in a 640 frame. */
i32 view_ox(void);

/* The wide view is on (F6 toggles it; DKE_LETTERBOX=1 starts in 4:3). */
i32 view_wide(void);
void view_toggle(void);

/* The frame for a room in play: the output's width in the wide view. */
void view_scene_frame(void);

/* The frame for a full 640 x 480 screen. A wider frame is cut to its
 * middle 640 columns first, so a screen drawn over the game (the menu's
 * reveal, the inventory) finds the picture it found in the original. */
void view_fixed_frame(void);

/* Left bar of the output, in output pixels: pointer positions from the
 * platforms are made relative to the frame with it. */
i32 view_bar(void);

#endif
