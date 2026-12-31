# Engine gaps

What is still missing from the dkev.exe port, what to reimplement, and what the port skips on purpose.
Per-function detail is in [metadata/exe-coverage.md](metadata/exe-coverage.md).

## Sources

`tools/ida7/dump.sh` dumps the exe with IDA Pro 7.0. That version has the 32-bit Hex-Rays decompiler and runs headless
with IDC only, so it needs no Python. The script replays the function names, global names and structs of the IDA 9
database (`tools/ida7/names.idc`, `tools/ida7/types.h`) and writes these files to `disassembly/ida7/`, which git ignores:

| File | Content |
|---|---|
| `c/<ADDR>_<name>.c` | Hex-Rays pseudocode, one file per function |
| `asm/<ADDR>_<name>.asm` | Assembly, one file per function, with cross-references |
| `dkev.c`, `dkev.asm`, `dkev.lst` | The full dumps |
| `index.json` | Name and C line count per address |
| `dkev_ida7.idb` | The named IDA 7 database, which can be opened in IDA 7.0 |

The dump does not carry the IDA 9 prototypes and comments: the MCP server cannot export them. Argument types are
therefore Hex-Rays guesses.

## Coverage (2026-12-12)

| | Functions |
|---|---|
| In the exe | 1343 |
| Cited by address or name in `src/` | 637 |
| Not cited, classified by hand: | 706 |
| - ported under another name | 222 |
| - partly ported | 0 |
| - missing | 0 |
| - not needed | 484 |

`tools/ida7/classification.json` holds the classification. Agents made it by reading the pseudocode. Large functions
were read in full; small helpers were judged from name, size and callers. Check a verdict before you rely on it.

## Reimplement

The packages are in priority order. Each package names its functions; port them with the `decomp` skill and cite the
address in a comment.

### 1. Pause (P key)

- Done (`src/pause.c`): the PAUSEDn screen with the cheat codes, sound pause / resume, and the clock shift
  around modal screens. PrintScreen (`src/screenshot.c`) writes SCnnnnn.PCX, 24-bit because the port's frame is.

### 2. Gamma and colour settings

- Done (`src/gamma.c`, `src/gamecfg.c`, `src/main.c`): the colour picker maths (0040C920, 0040CA80, 0040CBF0) and
  the `DKE.CFG` keys Brightness, Contrast, Saturation, Detail and Language.
- Not needed: 0040ACC0 is not a DirectDraw gamma ramp (the exe imports no gamma control). It is `render_game_background`,
  the picker's preview: it redraws the scene through the corrected palette when a slider moves. The port corrects
  every frame in `gamma_apply_pixels`, so the preview needs no extra step.

### 3. Level `.DAT` options and render modes

- Done (`src/envfx.c`): flash 0042F565/0046BE40 and environment tint 0040C010, applied to the frame at blit time.
- Not needed: coloured lights `ncolorlight` is 0 in the only DAT that has the key (level 13), so 0x4355E0 never runs.
- Done: wading (`clipzperso`, levels 30, 38, 39 and 48; with `multiclip`, one value per camera). It is the water height,
  not a level-of-detail switch. A node whose origin is under it is not drawn (sub_420D80, `scene_collect_tree`). An actor
  whose floor zone is under it gets foam specks where its body enters the water (0042A5E3), and in place of its shadow a
  ring of waves when it stops (0042B63D, 0042B0A6). Both are in `shadow.c`. `clipzvague` is read by the original but
  never used.
- Underwater mode (level 35): warp 0042FADF in `envfx.c` and bubbles 00430081 in `fx.c` are in. The bubble spawn period
  counts from the player timer at +0xD5C. `g_render_mode_flag` takes the DAT's `underwater`
  value (sub_457DD0) and becomes 2 on a camera with a flash colour (can_do_32k), until the next level.

### 4. Combat effects

- Done: enemy flame projectile, blood spray, smoke puffs and the flying imp P92 (`combat_damage.c`, `fx.c`, `combat_ai.c`).
- Done: P40 guard phase (+0xD70 == 2) of sub_460444 (`boss_guard_tick`). In other phases P40 now runs the common brain
  (before, it did nothing at all).
- Not done: the remaining part of sub_460444's else branch uses the same helpers as the common brain, so it needs no port.

### 5. Scripted fades and big animations

- Done: LIEU op 42 is Arkhan's change of form, hero 3 <-> 2 (`sub_42BE0E`, `lieu_hero_transform`). The companions are
  hidden and the room fades to black in 512 ms with the hero lit (0042BD44, 0042BC7C). The new form is spawned as a
  companion, both play "pNNtrans" and turn together alone on black, crossfaded by the old clip's window
  (0042EE82: old = mix(old, black, m), out = mix(new, old, 64 - m)). The camera turns toward a point 30000 above
  the hero in 300 ms with the focal going to 10240 / tan(0.5431), then moves along its axis to 180000 from it. At
  the end the player becomes the new form in the last pose of its clip, and the camera and companions come back.
  The port runs the steps one frame at a time instead of a blocking loop, and mixes in RGB instead of the 6-bit
  palette (`color_lookup`). The 16-bit
  path 0042EA19 is not needed (the port always takes the 8-bit one). Both forms hold the weapon while it plays. `DKE_TRANSFORM=<frame>` runs it headless.
- Done (`src/cjr.c`): the CJR big-animation player for LIEU op 17. CJR files are Autodesk FLC. Frame 0 (palette, BYTE_RUN and
  stamp chunks) is never applied, by the original either: the animation plays over the room's backdrop, and every later
  frame of the four files is one DELTA_FLC chunk. So the other chunk decoders (004552A0 to 00455840) need no port.
  Room and camera changes (cases 9, 10) and ESC wait while it runs. The fall offset of sub_454690 is skipped: it writes through
  `dword_4F91CC`, which nothing in the binary ever sets (null), so it looks dead.

### 6. Movies

- Done: subtitles (`DATAS>SBT>SC<nn>_<lang>.TXT`, drawn with the game font at y = 452), the `_nnn` end fade (ms, 0x4330DD; it is not a start frame), and the OVER
  card after movies 16, 21, 22 and 23 (`movie.c`, `scene.c`). Every movie shows its subtitles (the intro, the cinema
  screen and the scripts' ones), flat white and centred on the font's widths (sub_415CC0). Checked on SC01.
- Done: colour correction (`movie.c`, 00431D38, 004327B2, 00432A3B, 00432BE1, 00432D7D). Each movie caller passes the
  DKEGAME.CFG sliders as brightness, contrast / 2 and saturation / 2. At the default sliders (all 0) the saturation is
  still scaled by 0.8, so movies show a little less colour than the raw decode. The port builds the 555 table of the
  pixel format 4 branch, because its decoder gives 5 bits per channel.

### 7. Script ops, inventory and saves

- Done: every DIVERS op the level scripts use. Ops 5 (weapon charge), 6, 19 (Othello at the inn, HOTEL.DLL),
  20, 22 (save screen), 25 (give / take item), 27 (end of game), 28 (blood spray at a bone; `play_sound_at_position`
  is misnamed), 33 (credits page), 35 (cut the voice), 46 (Space held). Ops 13, 36 and 47 are used by no level.
- Done: save games hold the inventory, its saved copy, the hot keys, weapon charges, `word_509B40`, the score and
  `byte_4DCCC0`; a new game clears them. A loaded room skips its INIT, so the save also holds what INIT and the scripts
  set up, in the original's fields (sub_43AB20): objects and item positions (`object_save`), timers, queues, zones,
  effect records, script animations, the ambience, wall and floor flags, the movement and camera locks, the camera, and
  the companions' stance, walk and linked object. Beyond the original: a turned door keeps its angle and an animation
  its mode, in bytes the exe does not read. Saves up to 0.4.2 hold no objects: enter the room again once.
  Not saved: `byte_4DE3C0`, `byte_4F60E0` (work buffers) and the block at 543BEC..543C40 (not traced).
- Done: ranged shots take ammo (sub_475990) and stop at walls (get_distance_between_points); sabres and axes wear
  and break into their 'Q' copy (consume_action_resource, execute_counter_attack). The broken blade becomes the
  projectile (process_counter_attack, a3 = 0, mode -16384): it has no ground speed, so it drops from the hand and
  vanishes 12000 above the floor.

### 8. Objects across levels

- Done: LIEU LinkObjet (`LA_LINKOBJET`, 0x44B... case 0x20) now takes and releases the object for real: `weapon_link`
  (sub_47404E, palm bone from the script, word_509B40 row updated) and `weapon_unlink` (sub_474462). Checked in room 5 (Bogdaran's vial).
- Not needed: 0047306E and 00476E86 only keep a dropped item's position until the level is released, which the port's
  per-level object reset already does. 0047347E is the debug object editor.

- Done: the personas' own weapons (`weapon_persona_init`, sub_464F6D). The persona file gives the weapon (desc +0x97)
  and the bone it hangs from (+0x99, "accrochage arme": bone 30 `hacgau`, the left hip, for nearly all). A weapon model
  is `armea` > `armem` > `arme`: the first two seat it in the belt, the origin of `arme` is the hand grip. The clips'
  'e' messages move `arme` to the right palm (0x1B1F) and back (0x211F). Each persona loads its own copy, "OCnn" or
  "ODnn"; the port keeps the two apart from the eight object slots and out of the savegame.
- Done: weapons get their collision spheres (process_scene_root_node) when taken in hand or carried.

### 9. Renderer fidelity

- Done: textured face modes. In play the render mode is always 15 (every `Detail` maps to 15), so ATM face +0x30 & 15
  indexes `alternative_palette_data` from its third entry. The data has four values: 7 (untextured gouraud, 0x497CD9),
  15 (textured gouraud, 0x495BFA), 13 (textured, one GRD row from the face normal, 0x496833; the row is written by
  sub_420D80 at face +0x34) and 12 (texel unshaded, 0x4972E0). Mode 13 is on weapon blades (`arme`, `armeb`), mode 12
  on a few pieces (the shell casing, the flame, parts of P12, P47, P75, P96); the change is a few pixels on a held
  sabre. Over all 223 readable `.OME` files the only other modes are 4 (four faces of the flame, colour 251 unshaded,
  0x490C5E) and 0 (the `box` atoms in the low-detail slot, used only for shadow shapes). No face has the +0x2C flag
  0x400 that sends 0x490C5E to its table variant 0x4954B0.
- Done: colour-key texels. Material flag 0x200 (only P28 "CHEVEUX2" in the data) skips texels equal to the low flag byte (0x495B56).
- Done: faces crossing the near plane are cut at cz = -32768 (0x49A790) in the in-game batch path, with shade and texel interpolated. The only other path draws the debug cube.
- Done: matrix pose blend for CAN flag 0x800 (sub_415021, 0041553F, 0041560C, 00492AC0 to 00492F30, snapshot at
  0x465E65). The outgoing clip's pose is kept as per-bone matrices at entity +0x240, and each frame the bone turns
  from it toward the new pose by the blend fraction along the shortest rotation. Only one clip in the 5857 of the
  game has the flag: `g00dia08`, whose 2000 ms blend now runs linearly from the snapshot instead of easing.
- Done (`src/shadow.c`): actor shadows, the first pass of `update_game_hud` 00466D4F. Level 1 is the bone shadow
  (sub_433670), 2 and 3 the mesh shadow (`render_entity_bounds` 00416F70): low-detail atoms cast along the light
  direction, or full atoms cast from the light point. The setting `dword_4B7240` defaults to 4 as in the exe, which takes
  the actor's +0x94 (2 for the heroes). The light point is `600 * (lightx, lighty, -lightz)` of the camera, including the
  single-light DATs (no `multilights` key) that the port did not read before. The port fills a mask with its own
  rasteriser instead of 00417E40 / 00418300 / 00418470, and darkens through the GRD ramp. Not needed: the
  `byte_4DD9C0` choice between the two blit callbacks (a 20x20 tile map of the backdrop's depth: where it is all 0 the
  faster callback gives the same pixels), and the dirty-rectangle bookkeeping at entity +0x78..+0x84. `DKE_NOSHADOW=1` turns them off.
- Not needed: per-axis model scale `sub_48FCD0` (node +0x6C/+0x70/+0x74, 8.8 fixed point). Every node of the 223
  loadable `.OME` files holds 256, and the only runtime writer (effect types 3 to 6) writes 0x100.
- Not needed: the "alpha and shaded 2D blits" are the renderer's blit callbacks, installed for 8-bit mode by
  `__cfltcvt_init` (misnamed, 0x460CC9) and for 16-bit mode by sub_418679. 00477BB0 and 0047776C are the two shadow
  composites `render_entity_bounds` picks between (`byte_4DD9C0`): darken through the ramp where the mask is 0xFF,
  0047776C only over backdrop pixels; `shadow.c` does both in one pass. 004774BC is the depth-tested copy of an
  actor baked into the backdrop (`render_entity_with_ui` 004024AF, one depth per actor from `calculate_model_scale`);
  the port depth-tests every actor every frame. 004782DC, 004781E4 and 0047826B are the 16-bit versions.
- Done: foot ordering on idle restarts (`sub_41AD23`, 0041FB48). The leading foot along the facing becomes the planted
  node +0xF8 when the idle state restarts from a non-idle clip or from state 3.
- Done: adaptive shadow level (00406B51, 00406C30, in `actor_update_timing`). Every 10 frames, below 17 fps one actor's
  +0x94 drops by one (not below 1), above 30 fps one rises (up to 3). Levels start at 2 on each level load, so a fast
  machine reaches the full point-light shadow for every actor. +0x90 (the mesh render mode) is only ever set to 2.
- Done (`src/subtitle.c`): dialogue subtitles in the game font. Lines wrap at 520 pixels of FONTE11 widths
  (sub_4166A0), in a black box from x 72 to 635 ending at y 460, 19 pixels a line (update_display_state 00416AC0,
  004168F0). The colour is 206 for a hero, 152 for the companion and 237 for anyone else (dword_4B2AB4), shaded
  per pixel through the GRD at level 64 - row - col (00416950, 00416320 mode 9). A line without a voice lasts
  2000 ms per subtitle line. The debug-only line log (`debug_enabled`) is not kept.
- Not needed: "edge smoothing" 004542FD / 004540AD. It runs only in 16-bit colour (a 3x3 average where two images
  differ), and its only reference is the callback table sub_427C2B hands to the minigame DLLs (slot +0x120, beside
  the font routine sub_416950). The game's own renderer never calls it.
- Not needed: lip sync. The `bouche`/`coefbouche`/`gauche`/`droite`/`haut gauche`/`haut droite`/`bas` keys pick mouth
  vertices (sub_42DDED), and sub_42D81F moves them by the loudness of the playing voice. It runs from sub_4193CC only
  while entity +0xD88 != 0, and no code in the exe sets +0xD88: it is only cleared, by sub_4193CC and by the window
  focus callback 00461AF6. So the shipped game never moves the mouths, and 00461AF6 has nothing to reset.

### 10. Level 55

- Not needed: `LIEU55.DLL` cannot be loaded. The file on the disc copy at hand is 81920 bytes where its section table asks
  for 182272. No script moves to room 55 (the CHANGEPIECE targets end at 52) and there is no room data for it.
- Not needed: sub_491470 (node bounding radius and the bit 0x100 at +0x18) after a model loads. The exe reads neither;
  INVENT.DLL uses the radius, and `inventory.c` works it out itself.

## Skip

The port does not need these functions:

- MSVC C runtime and libm.
- Win32, DirectDraw, DirectSound, MCI, joystick and timer glue. The platform layer replaces them.
- The original memory manager, path manager, named-file cache and DLL loader.
- GIF, PCX, LBM and TGA loaders and savers, and the image encoders. The game data uses CIF.
- Bit-depth remapping and the 16-bit colour kernels (0049B086 to 0049D796). The port renders palette and GRD shading
  to RGBA32.
- The 3DS `.ASC` parser and the camera build (004204BF, 0042035A, 00420418). They run only when the cached `.INF` is
  missing, and the port reads the `.INF`.
- Wireframe, line and point primitives, the MMX rasterisers (never enabled), and the 3DF/Glide texture loader.
- Editor and debug code: `rectangle_editor`, the RemoteDev log (0x406D74), the debug variable viewer, the debug
  text prompt, and the zone overlay. The zone overlay is already ported as a debug view.
- Functions with no callers (`unused_*` and others).
