# DKE Changes
## A Dark Earth engine changes
- List of all changes during public version releases

## 0.5.4 - 2026-12-31

- fix: the other characters carry their own weapons: in the belt, and drawn into the hand when they fight. Only Arkhan's was shown
- fix: armed enemies can hurt Arkhan with their weapon, and each other: the Malrot holding Kalhi kills her if nobody steps in
- fix: a held weapon hits with its blade, not only with the arm behind it
- fix: with a key, a document or Dhorkan's stiletto in hand, Arkhan fights bare-handed. He kept the moves of the weapon held before, and after the flame-thrower no blow landed
- fix: a rare read past the end of the blood and flame colour tables

## 0.5.3 - 2026-12-25

- Windows: the game starts in full screen when `DKE.CFG` has the line `Fullscreen : 1`

## 0.5.2 - 2026-12-24

- Windows: Alt+Enter switches between the window and full screen. The picture keeps its 4:3 shape; Windows 95/98 changes the display to 640x480

## 0.5.1 - 2026-12-24

- the sound screen has a language setting, kept between sessions (#1). Without one, the game starts in the language it was installed in (`DIALOG/xx.CHK`), as the original does, instead of the one in `DKE.CFG`
- fan translations can be installed side by side, each in its own folder in `LANG`, and picked in the same list (see the README). The Czech, Polish, Portuguese and Russian ones are recognised, also when copied over the `US` or `GB` files
- fix: a translation in the `GB` folder had its item names in English
- the voices follow the language when the game folder has them
- fix: with the game in French, the menu showed the English pictures
- the window title no longer names the language or shows the frame rate; the debug panel has a "Frames per second" switch

## 0.5.0 - 2026-12-22

### Gameplay
- fix: loading a save brings back the room's objects (doors, props, items), its ambience and script animations, the walls a script opened or closed, the camera, and the companions' stance. They were missing until the room was entered again. Saves made with 0.4.2 or earlier do not hold them: leave the room and come back once
- fix: the intro and the cinema screen show their subtitles, and movie subtitles use the game font
- fix: a click in the inventory, options, dialogue or cinema screens could be missed
- fix: Arkhan keeps his weapon in hand while he changes form
- fix: underwater bubbles come at the original's times
- PrintScreen (F12 on macOS) saves a screenshot, SCnnnnn.PCX, in the game folder

### Controls
- one gamepad layout on every platform (see the README), with gamepads on macOS, Windows and Linux
- optional screen-relative movement on the left stick (L3 switches it)
- the stick turns the hero while he walks or runs
- the inn's board game and the brightness screen can be played with the arrows

### Platforms
- new: web browsers. The page imports the game folder into the browser, with nothing uploaded, and keeps the saves there
- new: iOS and iPadOS, with an on-screen pad, controllers and keyboards
- new: PSP (PSP-2000 or later)
- new: MS-DOS, with VESA 2.0 video and Sound Blaster 16
- new: Windows 95 and 98, and a 32-bit Windows build that does not need AVX2
- less work per frame on every platform: the backdrop, the shadows and the order of the faces
- Linux and Windows: sound, the full keyboard, mouse buttons and the right colours. Before, they were silent, read almost no keys and showed red and blue swapped
- Linux: finds the game files whatever their capitals, and runs on the Steam Deck
- fix: some sounds crashed the game on Windows and the PS Vita
- Vita and Android: a new install starts with the auto-target combat scheme

## 0.4.2 - 2026-12-17

### Tools
- 35cb1a8 fix: the story checklist no longer ticks chapter 2 when the battle-ax is taken from Dulnys; objects that other characters also carry count only in their place in the story

## 0.4.1 - 2026-12-17

### Gameplay
- 34f13cb fix: after New Game from the menu the hero walks again (his move set was cleared and never reloaded since 0.3.0)

### Tools
- 893b9a7 debug panel: "Story checklist" shows the current chapter's steps over the game and ticks them from the game state
- e734574 docs/CHECKLIST.md: playtest checklist from a new game to the credits

## 0.4.0 - 2026-12-17

### Gameplay
- 7d7f811 fix: the hero's strikes place the sword's hit spheres at every test, so they land at the same reach as the opponents' (before, only nearly overlapping strikes hit)
- 879f473 fix: night is kept in saves, and interiors load their day files at night
- 4b76881 fix: saves keep the labyrinth's blades (effect records)
- 7dab677 fix: dialogue lines come from the room just entered
- 1282e80 feat: the object table loads from OBJETS.CTX

### Platforms
- 5cd0849 CI builds the Android APK and the Vita VPK

### Tools
- 576a6ff the autoplay bot plays the whole game in one run, from a new game to the credits (tools/story.plan: 511 steps, 41 rooms), from chapter 3 (70ad6d3) to the Tomb (4b76881)
- the plan's new steps: `ignore:` (leave a persona alone), `p<hex>` (press once), `escort:` (a companion comes along on teleports)
- ce34172, b05c0ee, 9f44299 the bot fights the opponent the plan names, else the nearest; a stand step ends when that opponent draws
- 6076285, 5f9445f, 9cf8d36, 9e0ae07 fixes from the full runs: the tavern's creature scene, presses already done, the big door's dials, the wait for the next room
- docs/WALKTHROUGH.md: notes for every chapter of the route

## 0.3.0 - 2026-12-15

### Gameplay
- f797b5f fix: the room state (CHANGEPIECE's second argument) picks the room's picture, shade ramp and 2D animation variant, and is kept in saves: the lift car in room 10 is drawn
- e7d7001 fix: the lift ride carries the hero and companions down with the car (sub_454690)
- 7c50001 fix: Resume after the game-over sequence starts a new game instead of going back to the dead hero
- 3171288 fix: old saves and New Game after a load bring rooms back alive
- 56432b4 feat: a loaded game resumes the room's script where it was saved; 5ebdb51 game-wide countdowns survive room changes and saves
- 4fc1535 fix: a hero swap sets the player's navigation workspace
- 06bf402 feat: persona loot (INVENT.CTX); the strike flag is shared with the scripts
- bc2899b feat: hero autofight in LIEU61; broken weapons lose their blade
- d332ec9, 3f89ee3, 635e03e feat: the remaining DIVERS actions, CINEMA holding the pile until the movie plays, 2D script animations and FreeAnim

### Graphics
- 984564c fix: characters keep their textures in room variants without their own shade ramp (room 10 after coming back from room 20)
- 0d68036 fix: inventory models lose no polygons (back faces culled by the face normal, like sub_420D80)
- 797fc47 fix: Dhorkan and other characters drawn with their textures
- e7d9044 fix: shadows are hidden by nearer scenery and by the HUD
- a2c6eb8 fix: save thumbnails show the game, not the save point's black dissolve
- 391bb18, 7a0b969 feat: gun muzzle flash and parry sparks
- 77a5152 feat: the in-game HUD; d8d0e59 smoothed actor light

### Menus and inventory
- 0d68036 feat: inventory item list with the selection band and colours of the original, scroll thumb, shadow under the selected item, and a key/button to switch the objects and weapons pages
- 749c576 fix: the menu reveal slides in over the last movie frame or the game, on every entry
- 3ebfa8a feat: the menu intro reveal (two halves sliding in, then a sideways shake)
- 5321951 feat: Enter, Space, a click or a tap skip movies, the intro movies included
- c1f9884 feat: Enter (a pad's A) skips the current dialogue line
- 7537aab, aed7ca5, 36b50a7 fix: pad B goes back in menus; the save point and its save screen no longer reopen
- c5e84fd feat: the dialogue log is kept in saves
- af4c1b1 fix: the window title names the language set in DKE.CFG

### Platforms
- d51394f, aa50029 android: the right stick moves the pointer and R3 clicks; D-pad centre works as A
- 8c076d8, 803586d android: the game's logo as the launcher icon
- 527e626 the system pointer is hidden over the game window

### Tools
- b127057 debug panel (backquote, L3 on a pad): overlays, render switches, give every item, go to room
- afbe754, 0f0d3a2 and later: the autoplay bot follows a written story route (tools/story.plan) from a new game or a save, through chapter 2 to the lift to the lower city

## 0.2.0 - 2026-12-12

### Platforms
- 5f520d6 feat: Android build (NativeActivity) for phones and handhelds: gamepad, touch as the mouse, AAudio sound; `make android-install`, game data pushed with adb (platforms/android/README.md)

## 0.1.0 - 2026-12-12

### Gameplay
- 9907242 fix: every hit on an enemy uses the full damage rule ('Q' weapon base, blade wear, impact sound, enemy energy bar); corpses become floor zones; the COMBAT no-damage bit reaches the damage code
- 7509240 feat: the corruption meter rises and its level-script events fire (update_game_progression)
- 515fc4a feat: a second held object and the object exchange messages between characters; LinkObjet takes and releases objects
- 9da1df9 fix: EtatObjet inventory states apply to every object except scenery props
- 7e60cfc feat: companion distance tests for walking and idle fidgets
- 525b3aa feat: Arkhan's change of form, with the room fade, camera move and crossfade
- 8d7f530 feat: a broken blade drops from the hand as a projectile
- 4c62250 feat: underwater animations play at half speed
- 0ddd2b4 feat: wading in water levels (clipped bodies, foam, wave rings)
- 7c500f1 fix: foot ordering when the idle animation restarts

### Graphics
- fc3a981 feat: inventory item previews use the original camera distance and are clipped to their windows
- 09ab219 fix: grey parts of character models no longer turn blue (NaN hue clamp in the colour correction)
- a27e784 feat: actor shadows; colour correction for movies
- f54e7f7 feat: the shadow level adapts to the frame rate
- d56791b feat: dialogue subtitles in the game font, with speaker colours
- 2af5dd5, 54716eb feat: flat, unshaded textured and flat-colour face modes
- ac39814 feat: matrix pose blend between animations (CAN flag 0x800)
- aa5f07b feat: render mode from the level's underwater key and camera flash

### Earlier in this release
- a875b55 feat: blood spray, smoke puffs, flame burst and the enemy flame projectile; 83acec7 flying imp (P92) AI
- 5ee1805 feat: P pauses the game (PAUSED screen, cheat words, sound pause) and pauses/menus/inventory no longer advance game timers
- 2ef6bfb feat: first-run gamma picker (handle_screen_gamma_picker); 291613b brightness, contrast and saturation from DKEGAME.CFG applied to the frame
- 6ecb64e docs: engine gap plan (docs/ENGINE_GAPS.md) and per-function exe coverage from a full IDA 7 Hex-Rays dump (tools/ida7/dump.sh)
- a0e7df2 levels: every level's script variables named (LNN_* per level, 28 shared V_* in lieu_vars.h); all 55 level difftests clean
- b5d49e0 fix: day/night file letter: night-only levels 40, 43, 44, 51 load, and after nightfall rooms use their night files
- 8947fab feat: shell casings (create_shell_casing_effect, type 100)
- b74ef42 feat: object slots block creatures (process_entity_interaction)
- 98851c7 feat: blade trap (LAME) path
- 838ec80 fix: bubble, smoke and texture images load from DATAS>GLOBAL>IMAGES
- 532f3a8 feat: PosPerso body swap ids 0x62..0x67 (SOB86 transformation)
- 3bd52dc feat: ambient creatures (PlaceAnimal): rats, snakes, fish, birds, bats spawn, move, animate and draw in the room
- c51f1a1 fix: dialogue voices play from the speaker's position (stereo pan and distance), re-placed on camera cuts

## 0.0.1 - 2026-10-30

Every commit since the project began, newest first, one line each.

### 2026-10-30
- docs: game metadata catalogues and their generator (373f958)
- fix: level 7 stairs block, locks kept across rooms, debug HUD (390019c)
- inventory: weapon hotkeys, item use, combinations, original screen art (bc1c87d)
- fix: crash leaving a room while an actor holds a weapon (700327b)
- menu: mixed INVENT2 clicks instead of queued INVENT1 (e1d4c3b)
- audio: fix silence when the game starts after a movie (80bf309)
- audio: pace the mixer by the device queue, several buffers deep (68745f1)
- build: fix Linux and Windows CI builds (8d9e4e0)
- ci: build macOS, Linux and Windows; release on v* tags (5dc06b8)
- menu: files screen, save and load (sub_43E038) (cd07b1b)
- build: compile for Windows with mingw (argv, unsetenv, M_PI) (b5a28d4)
- menu: dialogues screen (sub_46A4D5) and the heard-lines log (6e3f584)
- menu: cinematics screen (sub_441E43) (51a68ff)
- menu: sound screen (sub_440B92) (ebeb193)
- gamecfg: DKEGAME.CFG settings, first-run intro (a07ceac)
- lieu_cb.h: keep g_movie_seen inside the include guard (0fdae7f)
- lieu: export g_movie_seen for the cinematics menu (d0b9767)
- menu: DKE_MENU_ACTION opens a sub-screen at startup (headless tests) (8ea602a)
- menu: move to src/menu, original button map, Esc opens the quit box (4f886dd)
- movie: centre the picture vertically (d44f744)
- lieu: corpse search opens the pickup screen once (7111a74)
- movie: queue audio ahead of the picture (28a4b14)
- audio: fix ls_tick timebase, long voice WAVs, and dialogue skip (4ec815e)

### 2026-10-29
- remove files (b819df7)

### 2026-10-26
- audio: mix on a dedicated thread (fe30ef1)
- audio: mixer clock is the wall clock, adaptive lead, fed inside the inventory (4304753)
- fix: put the held weapon away before a room change frees the objects (cffd084)
- chore: stop tracking the disassembly folder (kept locally, ignored) (c02df68)
- inventory UI: readable item list; DKE_GIVE test hook (1f1440a)
- fix: use-after-free of the hero's floor zone on a room change (f105073)
- feat: levels 3, 12, 14, 23 follow the official patch DLLs (0dd6ca5)
- feat: level 61 script (LIEU61.DLL native port) (bbfa751)
- refactor: one copy of the older-version event handlers (levels 33, 47, 50, 53, 54) (5094a4a)
- feat: level 54 script (LIEU54.DLL native port) (c9e0c7a)
- feat: level 99 script (LIEU99.DLL native port) (a48bf3e)
- feat: level 53 script (LIEU53.DLL native port) (f930bd4)
- feat: level 52 script (LIEU52.DLL native port) (00e999a)
- fix: level 50 event4 case 30 and event5 OB_VIAL fall through as in the DLL (bd516eb)
- feat: level 50 script (LIEU50.DLL native port) (2471e64)
- feat: level 51 script (LIEU51.DLL native port) (aa04662)
- tools: annotator keeps trigger wrappers in the port list (b156c23)

### 2026-10-25
- tools: lieu_difftest/lieu_annotate fixes for levels 4, 16, 33 (1c34c79)
- fix: level port bugs found by lieu_difftest (levels 4, 16, 20, 33) (74fa0a9)
- feat: level 48 script (LIEU48.DLL native port) (1a18b39)
- fix: level 47 event4 case 30 and event5 OB_VIAL fall through as in the DLL (290650d)
- feat: level 47 script (LIEU47.DLL native port) (6c63d61)
- tools: lieu_difftest covers event4/5/6; fixes it found (0d7b29d)
- feat: level 49 script (LIEU49.DLL native port) (4b2deb4)
- feat: level 43 script (LIEU43.DLL native port) (8268d3d)
- feat: level 45 script (LIEU45.DLL native port) (8296ebe)
- feat: level 44 script (LIEU44.DLL native port) (1cc3ca3)
- feat: level 46 script (LIEU46.DLL native port) (478b8a7)
- feat: level 42 script (LIEU42.DLL native port) (b0a305e)
- feat: level 41 script (LIEU41.DLL native port) (f570d20)
- feat: level 40 script (LIEU40.DLL native port) (1fe8d78)
- feat: level 39 script (LIEU39.DLL native port) (ac2970c)
- feat: level 36 script (LIEU36.DLL native port) (94f83d3)
- tools: annotator shows two-letter strings again ("ar") (2cf26ad)
- feat: level 37 script (LIEU37.DLL native port) (6a4e413)
- chore: stop tracking Python bytecode (d9be15c)
- feat: level 38 script (LIEU38.DLL native port) (3a7b10a)
- fix: event5 clears the script busy flag on entry (0x100022CA) (aedfbf3)
- feat: level 33 script (LIEU33.DLL native port) (131a9af)
- chore: drop leftover translator warnings from level 3 and 6 (e4b4628)
- fix: level 32 trigger 14 increments its dialogue counter (0x1000DD28) (9ece10f)
- feat: level 31 script (LIEU31.DLL native port) (34f9894)
- feat: level 35 script (LIEU35.DLL native port) (650ae85)
- feat: level 32 script (LIEU32.DLL native port) (404f19f)
- feat: level 34 script (LIEU34.DLL native port) (81de17f)
- fix: level script port bugs found by lieu_difftest (7dfd358)
- tools: lieu_difftest — differential test of level ports against the DLL (dbd51c4)
- feat: level 4 script (LIEU04.DLL native port) (bf8cd67)
- feat: level 30 script (LIEU30.DLL native port) (5999113)
- fix: the scripts' game clock ST(0x960) is the game time (5599e55)
- feat: level 28 script (LIEU28.DLL native port) (27e34d0)
- feat: level 27 script (LIEU27.DLL native port) (6e11d63)
- feat: level 29 script (LIEU29.DLL native port) (409c5a4)
- feat: level 26 script (LIEU26.DLL native port) (c748b62)
- feat: level 25 script (LIEU25.DLL native port) (84ff8f7)
- feat: level 24 script (LIEU24.DLL native port) (6041657)
- feat: level 23 script (LIEU23.DLL native port) (d8b40a1)
- test: headless runs close the inventory screen by themselves (28b4334)
- feat: level 18 script (LIEU18.DLL native port) (7b8db03)
- tools: annotator re-disassembles code that follows a switch table (efdf00c)
- feat: level 21 script (LIEU21.DLL native port) (a346c48)
- tools: translator goto labels keep the full address (6aeb977)
- tools: translator labels keep the full address (74a85fd)
- feat: level 22 script (LIEU22.DLL native port) (e8eb090)
- feat: level 20 script (LIEU20.DLL native port) (71e92ea)
- fix: level 15 DLL globals restart on every room load (d94235e)
- feat: level 19 script (LIEU19.DLL native port) (f826198)
- feat: level 15 script (LIEU15.DLL native port) (866fc62)
- feat: level 16 script (LIEU16.DLL native port) (327533c)
- feat: level 12 script (LIEU12.DLL native port) (eae8e92)
- tools: annotator sizes stop at int3 padding (623a21a)
- feat: level 10 script (LIEU10.DLL native port) (9ca4273)
- feat: level 14 script (LIEU14.DLL native port) (031e71b)
- tools: annotator tags C runtime functions in the port list (a080392)
- feat: level 11 script (LIEU11.DLL native port) (5a48d31)
- feat: level 13 script (LIEU13.DLL native port) (ded2dd2)
- tools: annotator handles case-index tables and code fragments; translator arities (3d764fe)
- feat: level 8 script (LIEU08.DLL native port) (fde21c7)
- feat: level 6 script (LIEU06.DLL native port) (b9e415d)
- feat: level 5 script (LIEU05.DLL native port) (eb97719)
- fix: Divers(DV_ANIM_NAME) result reaches the scripts as text (baaa318)
- feat: level 7 script (LIEU07.DLL native port) (7639490)
- feat: level 9 script (LIEU09.DLL native port) (e03c911)
- refactor: name event, item and start-point ids; annotator and guide from the L03 pilot (3ceda4d)
- feat: typed ColObjet/Simult/JoindreObj/PlaceAnimal/LoadAnim/PauseAnim callbacks (8074e15)
- feat: level 3 script (LIEU03.DLL native port) (6e71a58)
- docs: level porting guide; level dispatch table generated from the ports present (76ea159)
- refactor: greeting scene helper is shared; annotator names the shared functions (9d6d05d)
- refactor: shared level-script code and a DLL annotator for the level ports (4776b94)
- refactor: name the understood script variables of levels 1 and 2 (4a9ddb0)
- refactor: name the level, weapon, held-item and special-mode slots in level scripts (9f66292)
- fix: engine copies the scripts read live in the script state block (90984ca)
- refactor: name persona ids, DIVERS ops and engine slots in level scripts (d860dc7)
- refactor: level 1 split like level 2 (lieu01.c / lieu01_trig.c / lieu01_int.h) (0ec465a)
- refactor: LIEU callbacks use the original command names (0bb2348)
- feat: hero swap (sub_465278) — Arkhan puts on his uniform (b4bbe9b)
- feat: level 2 script (LIEU02.DLL native port) (f43d975)
- refactor: per-level LIEU script dispatch (levels.c) (f4699be)
- refactor: level scripts live in src/levels/ (4bbe293)
- feat: combat (AI, player controls, damage, held weapons) (6f5cd8c)
- feat: inventory, item pickup and the inventory screen (3532e05)
- feat: MOD music (built-in tracker port) (41e1285)
- feat: head tracking, mesh scaling, screen transitions (63c4a2a)
- feat: remaining LIEU actions for level 1 (b11f1eb)
- feat: in-game sound effects (sfx.c) (3860b42)
- feat: complete layer_op (Divers, sub_446E19) (e8a15cd)

### 2026-10-24
- feat: level props and items (objects) (5200439)
- feat: backdrop animations (anim2D) (8216954)
- fix: turn keys, new-game opening, window drawing (bcf483e)
- feat: textured, gouraud-lit character models (076d160)
- fix: script input, camera zones, persona vars and room change timing (9bb7c8f)
- fix: draw no-material faces with their own colour (771d9a2)
- fix: camera matrix for every view, actor depth order, collision, turn sign (ee3c7a8)
- feat: queued dialogue and camera actions with the engine's timing (0f5156c)
- feat: actor movement, locomotion controller, walk system, script timing (becf2d9)
- feat: real actor entities, CAN animation records, engine camera convention (f950e81)

### 2026-08-28
- fix: re-derive node parent links, the on-disk ones are stale (25c85bb)
- feat: port proxy box atoms and per-limb collision spheres (462f5d6)
- feat: port 3DITOR object hierarchy loader (.OBC/.ATM/.OME) (f99c6f0)

### 2026-08-22
- various implementations (0d5fdc9)

### 2026-08-01
- feat: implement glyph bitmask walk, text_find_int, fix inverse-Z LUT, wire companion calls (67b272a)

### 2026-07-29
- feat: wire weapon-slot table, fix game_init combat mode, expose set_entities_combat_mode (7895fd9)
- feat: implement ls_fill_rect, ls_invert_rect, ls_box, hud_animate_ticker (7637dff)
- feat: fix set_entities_combat_mode, clean stubs, rename palette helpers (0271319)
- feat: implement cp_init/cp_uninit colour-pack codec buffers in movie.c (1049ada)
- feat: implement HUD renderers, clean stub prefixes, wire display_weapons_inventory (9ce0be8)
- feat: implement overlay_cursor_image, apply_model_transform, update_player_interface (a2f4fe0)
- feat: wire graphics_context palette, clean stale TODOs (d38363d)
- feat: wire input_state_table, font bitmask table, implement ls_get_filedate (a7e3ba2)
- feat: wire scene globals, expand update_game_time_entities, link bone slots (03e0fa5)
- feat: wire dialogue buffer (byte_4F60E0) to player entity +0xCD8 (0a21f2b)
- feat: implement inverse-Z LUT, sprite effect, sound cleanup, viewport wiring (64f8459)
- feat: implement setup_creature (sub_44F2A0) with mat_load (7ad9694)
- feat: wire weapon system across player + scene modules (7ec4078)
- feat: implement weapon system, creature table export, palette sort (9a1f64b)
- feat: implement degradable object pool, zone transitions, fade scan (77cc6ee)

### 2026-07-28
- refactor(scene): rename implemented stubs to proper function names (3f9a480)
- feat: implement stubs across game_init, scene, menu, player (3e024a2)
- feat(player): implement entity class ID + post-weapon setup (9a9174e)
- feat(scene): implement update_game_time_entities (sub_40636D) (4ae6d8c)
- feat: zone trigger scanner + game_init phases 25-38 (df2fe04)
- feat(game_init): proper entity/weapon slot tables (9d55042)
- feat: fill game_init phases + player entity fields (d813939)
- feat: nav grid builder + LIEU combat bootstrap (e616086)
- feat: world controller loader + scene stub implementations (f113cad)
- feat: MAT material library loader (sub_45018B) (9d3f25f)
- feat(game_init): implement objets.txt parser (phase 40) (f68a60c)
- feat(scene): implement display mode, gametime, render buffer overlay (8cebcc0)
- feat: bone registration, hierarchy init, game_init phase 17 (007d9cf)
- delette un filees (737e898)
- feat(font): FNT+CIF atlas loader with proportional width support (dedb22d)
- feat: entity struct definition + brightness map + phase 21 (111201b)
- feat(game_init): implement phase 21 — secondary entities + bubbles (bc810ba)
- feat(game_init): implement phases 14 and 39 (edfbdfa)
- feat(game_init): implement phases 11-13, remove dead phase 24 (3856fa4)
- fix: game detection, dialogue auto-advance, menu stub dispatch (74b99c2)
- feat(lieu): complete LIEU01.DLL native port with entity tracking (809a9eb)
- fix(scene): per-camera projection reload + script-driven camera (start on cam6) (0aa8656)
- fix(model): decode all atoms (head restored) + slot-aligned skinning (cf92cf7)
- fix(model): skeletal bone rotation + P12 skeleton (Kaly visible) (5d779b8)
- feat(input): arrow keys walk the player; camera follows automatically (a9ce4d0)
- feat(scene): auto camera switching by player position (414f222)
- feat(lieu): room transitions via CHANGEPIECE (walk between levels) (a2d154a)
- fix(scene): reload projection + pitch on camera switch (bcd91ab)
- feat(scene): render the controlled player avatar during walking (4c9e052)
- feat(model): scene-light shading + tuned GRD highlights (3b37444)
- feat(model): authentic GRD shade-ramp character shading (eee80bb)
- feat(model): per-face flat directional shading for character volume (f91be04)
- feat(model): palette-indexed character coloring (real per-material colors) (b5c8871)
- fix(audio): non-blocking voice playback — kills dialogue FPS dip + subtitle lag (bb0eb15)
- feat(scene): place rasterized characters on the scene + headless screenshot (62102bb)
- feat(model): rasterize characters through the real in-game camera (8a6efb9)
- fix(scene): place player on Y=0 floor plane with personas (ab29c3a)
- fix(scene): correct perspective camera -> Arkhan/Kaly meshes on-screen (0d075b4)
- feat(lieu): input-advance dialogue + full-width caption bar (21e5f54)
- feat(lieu): English captions + black caption box (b1c3430)
- feat(lieu): trigger-driven opening conversation on zone entry (1c25cc7)
- feat(lieu): player in LIEU world space -> walking fires zone triggers (cf358f9)
- feat(lieu): dialogue subtitle + spoken WAV (7b24781)
- feat(lieu): persona ARR01 animation (per-persona CAN + skeleton) (9604147)
- feat(lieu): project personas at true world positions (5f8a42a)
- feat(lieu): per-persona meshes (P00.OME / P12.OME) (1ebdffb)
- feat(lieu): render placed personas as 3D character meshes (7f3115c)
- feat(lieu): anchor persona labels at INF character-stand position (7386c7c)
- feat(lieu): runnable new-game flow + persona labels + test harness (3fc0157)
- feat(lieu): native LIEU01 level scripting + engine bridge (faa7c9c)

### 2026-07-07
- docs: LIEU runtime emulation design plan (M6 pass 3+) (dbf8f41)
- docs: full LIEU DLL opcode map — init verified state-independent (1e70e1d)
- docs/PLAN: mark M6 pass 1 landed, spec pass 2 (5f50446)
- lieu: native replay module (M6 pass 1) (d257788)

### 2026-07-06
- lieu: option-c bytecode extraction — 55 level scripts landed (6b050f0)
- model stuffs (6155441)
- docs: LIEU DLL structural analysis (Slice C blocker) (c41b0c2)
- docs: PLAN.md — record Slice F pass 6e (camera anchor from INF) (8e13225)
- scene: Slice F pass 6e — per-camera screen anchor from INF projection (ba9782f)
- scene: Slice F pass 6d — per-frame bone hierarchy propagation (T+R) (7f07388)
- scene/model: Slice F pass 6 — OBJC hierarchy + CAN mapping + INF camera pitch (b16cad8)
- model stuffs (2dafe9f)
- model_ome: chunk inventory pass + debug HUD in scene (29b0955)
- scene: WASD moves cube through world; screen anchor from world X (315ca9d)
- model: re-enable scene Z-test with world-space depth (13234c0)
- scene: log Z sample points at camera load to seed near/far probe (819e68c)
- scene: parse L<lvl>.DAT plain-text config (f5b8821)
- docs/PLAN: log Slice F pass 1+2 land + pass 3 blocker (e156414)
- model: perspective projection + pitch tilt (119b78f)
- model: fix backface cull sign; floor L; disable Z until decoded (c879e54)
- model: scanline triangle rasteriser + backface cull (Slice F p2) (99919db)
- model: placeholder 3D cube + L/Z-aware software renderer (Slice F p1) (cf069a2)
- scenes (a59e2ae)
- scene: L for models only, decode INF camera count (494e69b)
- scene: composite L light map onto F backdrop, load Z depth (3fdcca0)
- scene: cycle cameras with arrows, Esc returns to main menu (8512b7b)
- scene: render L01 camera-0 backdrop after NEW GAME (64cfac1)
- menu: land sub_4374B0 fill-in, blit MENU sprite opaque (9dc5d97)
- menu: fix subrect blit R/B swap; guard hovered_item=-1 log (6e29640)
- menu stuffs (ef90e10)
- menu and scene stuffs (d10c96f)
- menu stuffs (e8f936e)
- menu stuffs (5ba71be)
- startup procs (c627799)
- startup procs (2e87cb1)
- video, audio, font (c67c9e4)
- multiple things, including video decoder (19908db)

### 2025-07-13
- update ida file (ebe516f)

### 2025-05-25
- starting up systems (c152aca)

### 2025-05-19
- rearrange to be closer to the reversed code (e4dff4c)
- disassembly files (185e199)
- build basic windowing (5327cbb)

### 2025-05-03
- project structure (e0d3579)
- Initial commit (bf9af44)

## 0.0.0 - 2025-05-03:
	- Project begins
