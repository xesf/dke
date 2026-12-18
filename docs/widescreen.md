# Wide view

Dark Earth draws every room as a fixed 640 x 480 camera shot. The port can
show the rooms wider than that, and switch between the wide view and the
original 4:3 view at any time.

This is work in progress. Step 1 (the engine) is done: the wide frame and the
toggle work, and the side bands are black. Step 2 adds picture to those bands
for one room. Step 3 decides whether to do the whole game.

## Use it

| Setting | Effect |
|---|---|
| `DKE_ASPECT=16:10` | 768 x 480 output. The default on macOS, Linux and Windows. |
| `DKE_ASPECT=16:9` | 854 x 480 output. |
| `DKE_ASPECT=4:3` | 640 x 480 output, as before. The default on Android and the Vita for now. |
| `DKE_LETTERBOX=1` | Start in the 4:3 view on a wide output. |
| F6 | Switch between the wide view and the 4:3 view (macOS, and Android with a keyboard). |

The output never changes shape while the game runs. Only the frame inside it
does.

## How it works

The output is 480 lines high and as wide as the aspect. The frame the game
draws into (`state->graphic.width`) is one of these:

- The output's width, while a room is played in the wide view.
- 640, for everything else: the menus, the inventory, the save and load
  screens, the pause screen, the Yong board, the debug panel and the 4:3 view.

`ls_present` (`src/libsys/graphics/graphic.c`) puts a 640 frame in the middle
of a wider output, with black bars. Every frame reaches the platform through
it. The platforms subtract the bar (`view_bar()`) from pointer positions.

`view_scene_frame()` switches to the room's frame before each room frame is
drawn. `view_fixed_frame()` switches to 640 when a full screen opens. It keeps
the middle 640 columns of the wide frame, so a screen drawn over the game
finds the same picture as in the original.

In a wide frame the room's 640 x 480 pictures sit at `x = view_ox()`, which is
`(frame width - 640) / 2`. These pictures are the backdrop F, its depth Z and
its light map L. The code follows two rules:

- **Projections add `view_ox()` to the screen x.** This covers the scene's
  INF projection (`scene_project_world`, `scene_fx_project`), the model
  centre (`model_cx` in `src/model.c`) and the shadow writes.
- **Lookups into the pictures subtract it.** This covers Z in the
  rasterizer and in particles, L for actor light, and the backdrop index for
  shadows. A point outside the picture has no depth (nothing hides an actor
  there), and an actor takes the light of the nearest edge.

The HUD is drawn into the backdrop, so it stays at the picture's lower-left
corner. Subtitles, enemy bars and 2D backdrop animations are placed on the
picture too. Sound pans over the picture's width.

## Check it

The middle 640 columns of a wide frame must equal a 4:3 frame. Take the same
shots in both views and compare them:

```sh
cd bin/game
for a in 16:10 4:3; do
  DKE_ASPECT=$a DKE_AUTOPLAY=1 DKE_AUTOPLAY_PLAN=../../tools/story.plan \
  DKE_FASTCLOCK=50 DKE_NOAUDIO=1 DKE_NOMOVIE=1 DKE_NEWGAME=1 DKE_FRAMES=11500 \
  DKE_SHOT=500+700 DKE_SHOT_PATH=/tmp/ws/${a/:/} ./dke
done
```

All 16 shots of that run match. Anything in the side bands is an actor or an
effect outside the original picture.

## Not done yet

- Picture in the side bands. The plan for step 2: rebuild the missing strips
  of a shot from the room's other cameras (their backdrops, Z and camera
  matrices), and fill what no camera sees with outpainting.
- A pad button for the toggle, and saving the choice in the options.
- Wide output on Android and the Vita (the code is ready; it has not been
  checked on the devices).
- Windows: no pointer offset and no F6 key, as that platform maps neither.
- An off-screen check: a character waiting just outside the picture is now
  visible in the black band.
