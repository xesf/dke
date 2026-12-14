#pragma once

/*
 * shadow.h — actor shadows on the floor (update_game_hud 0x466D4F, first pass).
 *
 * Before the actors are drawn, each one drops a shadow: its shape is filled
 * into a coverage mask, and the backdrop under the mask is copied darker
 * through the shade ramp (the dword_511790 / dword_5317A0 blit, from
 * render_buffer1 to render_buffer2). The level comes from the DKEGAME.CFG
 * setting dword_4B7240, or from the actor's own +0x94 when it is 4:
 *   1  sub_433670: five triangles between seven bones, shade column 18
 *   2  render_entity_bounds 0x416F70 with the low-detail atoms (slot 1),
 *      cast along the light direction
 *   3  render_entity_bounds with the full atoms (slot 0), cast from the
 *      light point
 * Modes 2 and 3 use the shade column 30 - (light >> 3) * 0.7, where light
 * is the actor's +0x64 (the light-map byte under it * 0.75).
 */

#include "libsys/common.h"
#include "libsys/graphics/graphic.h"
#include "entity.h"

/* Camera for the shadow pass: the scene's world -> camera matrix
 * (g_proj_R / g_proj_T, same layout as transform_vector) and the focal
 * scale param[24]. */
typedef struct {
    i32 R[9];
    i32 T[3];
    i32 gscale;
} shadow_cam_t;

/* Shadow level for an actor: 0 none, 1 bones, 2 low-detail mesh, 3 mesh.
 * `setting` is dword_4B7240; `underwater` is render_mode_flag == 1. */
i32  shadow_level(const entity_t *e, i32 setting, b8 underwater);

/* Draw one actor's shadow into fb (RGBA, byte 0 = R). `bg` is the 8-bit
 * backdrop with its palette, `grd` the 256 x 64 shade ramp (or NULL: halve
 * the colour), `light` the light point texture_library (world units),
 * `light_s` the actor's +0x64. Pixels already in a shadow this frame are
 * not darkened twice: the original copies from the clean backdrop. */
void shadow_draw(entity_t *e, i32 level, const shadow_cam_t *cam, const i32 light[3], i32 light_s,
                 u32 *fb, i32 fb_w, i32 fb_h, const bmap_t *bg, const u8 *pal, const u8 *grd);

/* The depth test for the next shadow_draw calls: a pixel whose Z image
 * value is above `zval` (nearer: scenery in front, or the HUD stamped 0xFF)
 * keeps its colour. z NULL: no test. */
void shadow_set_depth(const bmap_t *z, i32 zval);

/* Start a frame: forget which pixels are shadowed. */
void shadow_frame_begin(void);

/* Wading (the level DAT's clipzperso, update_game_hud 0x466D4F): an actor
 * whose floor zone (+0xA8, height at +0x1E0) lies under the water height
 * `clipz`. Its foam level +0xE68 climbs to 256 in 512 ms while it moves
 * (+0xCEC or +0xD04) and falls back when it stops (+0xE60 on, +0xE64 when). */
b8   wade_active(const entity_t *e, i32 clipz);
void wade_update(entity_t *e, i32 now);

/* sub_42B63D + sub_42B0A6: in place of the shadow, a ring of waves on the
 * water around a still actor, fading 3 s after it stops. */
void wade_ripple(entity_t *e, i32 now, i32 clipz, const shadow_cam_t *cam, u32 *fb, i32 fb_w, i32 fb_h,
                 const bmap_t *bg, const u8 *pal, const u8 *grd);

/* sub_42A5E3: foam specks around each joint where the body enters the
 * water, drawn before the actor. */
void wade_foam(entity_t *e, i32 clipz, const shadow_cam_t *cam, u32 *fb, i32 fb_w, i32 fb_h,
               const bmap_t *bg, const u8 *pal, const u8 *grd);
