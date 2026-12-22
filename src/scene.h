#pragma once

/*
 * scene.h — Level loader / scene bootstrap
 *
 * Exports scene_load_level (0046DFEC), the per-frame scene_render and the
 * hooks other modules call into the scene.
 */

#include "libsys/common.h"
#include "libsys/system.h"

/*
 * 0046DFEC — scene_load_level_46DFEC
 *
 * Loads the LEVEL_ID-th level's config + assets from DATAS/L%02d/.
 * Sets world_state, world_controller, player_entity globals and
 * zeroes related counters before handing off to rendering.
 *
 * Returns 0 on success, non-zero on error (file missing = log + continue;
 * other errors log and return 1).
 */
i32 scene_load_level(i32 level_id);

/* scene_release_level_resources_46E4A8: stop the room's script, empty the
 * companion slots and free the room's world data, before another level
 * loads. */
void scene_unload_level(void);

/*
 * scene_render — per-frame render of the currently loaded scene.
 *
 * Blits the current camera's foreground CIF into the front buffer.
 * Handles input: Left/Right arrows cycle camera 0..6; Esc requests a
 * return to the main menu.
 *
 * Return value:
 *   0 — stay in scene state
 *   1 — user pressed Esc; caller should flip menu.state back to MAIN
 */
i32 scene_render(system_t *sys);

/*
 * scene_release — free any bmaps loaded by scene_load_level / scene_render.
 * Call before returning to the menu or on shutdown.
 */
void scene_release(void);

/* dword_506B9C: the combat meter (OB86 / OB71 set it to 0x124F80). */
void scene_set_combat_meter(i32 v);
/* sub_45619D: rebuild the navigation grid (after VireCol). */
void scene_rebuild_nav(void);
i32  scene_render_mode(void);   /* render_mode_flag: 1 underwater, 2 camera flash */

/* Arkhan's change of form (sub_42BE0E): mode 0 off, 1 room fade (value =
 * brightness 0..32), 2 both forms on black (value = mix 0..64 toward the
 * companion, the new form). The camera calls override the room camera
 * until scene_cam_restore. */
void scene_xform_set(i32 mode, i32 value);
void scene_cam_save(void);
void scene_cam_restore(void);
void scene_cam_get(f64 eye[3], f64 fwd[3], i32 *gscale);
i32  scene_cam_ground_axes(f64 up[2], f64 right[2]);   /* port: stick movement */
i32  scene_camera_forced(void);
void scene_restore_camera(i32 camera, i32 forced);     /* a loaded game */
void scene_movie_subtitles(void);          /* before ls_play_movie: show its subtitles */
void scene_cam_look(const f64 eye[3], const f64 target[3], i32 gscale);

/*
 * scene_get_camera_zfar — far-plane world distance for a camera as read
 * from L<lvl>.DAT (zbufferN). Returns 1000 (a sane default for L01-ish
 * rooms) when the DAT config wasn't loaded or the index is out of range.
 * Callers use this to un-normalise the 8-bit Z bmap into world depth.
 */
i32 scene_get_camera_zfar(i32 camera);

/* set_entities_combat_mode @ 0x406AC3 — set entity+0x90=2 and entity+0x94=2
 * on player, companion, and secondary companion. Called from game_init and scene_load_level. */
void set_entities_combat_mode(void);

/* The darkness meter (score_counter, 0..0x3FF) and the HUD redraw,
 * update_player_interface(game_context, 1). */
i32  scene_score_get(void);
void scene_score_set(i32 v);
void scene_hud_refresh(void);

/* sub_435A65 support: the light-map sample under an actor (-1 without a
 * camera), and a counter bumped on every camera change. */
struct entity_s;
i32  scene_actor_light(struct entity_s *e);   /* entity_t */
u32  scene_camera_serial(void);
