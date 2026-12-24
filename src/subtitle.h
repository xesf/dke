#ifndef SUBTITLE_H
#define SUBTITLE_H

#include "libsys/common.h"

#define SUBTITLE_MAX_LINES 10
#define SUBTITLE_LINE_LEN  100

/* Speaker kind, dword_4B2AB4 (sub_46BC74): picks the text colour. */
#define SUBTITLE_HERO      1   /* speaker id 0..3: colour 206 */
#define SUBTITLE_COMPANION 4   /* the actor in companion_entity: colour 152 */
#define SUBTITLE_OTHER     5   /* anyone else, or no speaker (-1): colour 237 */

/* sub_4166A0 @ 0x4166A0: wrap `text` at `width` pixels of the game font.
 * Returns the line count (at least 1). `lines` may be NULL. */
i32 subtitle_wrap(const c8 *text, i32 width,
                  c8 lines[SUBTITLE_MAX_LINES][SUBTITLE_LINE_LEN]);

/* update_display_state @ 0x416AC0: the black box (x 72..635, bottom 460)
 * and the wrapped lines in the game font, shaded through `grd`. Returns 0
 * when the font is not loaded, so the caller can fall back. */
i32 subtitle_draw(u32 *fb, i32 fb_w, i32 fb_h, const c8 *text, i32 kind,
                  const u8 *pal, const u8 *grd);

/* sub_415CC0 @ 0x415CC0: a movie line, flat white, centred. 0 when the font
 * is not loaded. */
i32 subtitle_draw_movie(u32 *fb, i32 fb_w, i32 fb_h, const c8 *text, i32 y);

/* Port: one line centred on x = cx, in a flat 0xBBGGRR colour. Returns its
 * width, 0 when the font is not loaded. */
i32 subtitle_draw_label(u32 *fb, i32 fb_w, i32 fb_h, const c8 *text, i32 cx, i32 y, u32 bgr);

#endif
