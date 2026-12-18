# Wide view

Dark Earth draws every room as a fixed 640 x 480 camera shot. The port can
show the rooms wider than that, and switch between the wide view and the
original 4:3 view at any time.

This is work in progress:

1. The engine (done): the wide frame and the toggle work. The side bands are
   black unless the extension pack has picture for the shot.
2. One room (done for one shot): the bands of the bedroom's camera 0 are
   rebuilt from the room's other cameras. See "Extension art" below.
3. Next: decide whether to do the whole game, and how.

## Use it

| Setting | Effect |
|---|---|
| `DKE_ASPECT=16:10` | 768 x 480 output. The default on macOS, Linux and Windows. |
| `DKE_ASPECT=16:9` | 854 x 480 output. |
| `DKE_ASPECT=4:3` | 640 x 480 output, as before. The default on Android and the Vita for now. |
| `DKE_LETTERBOX=1` | Start in the 4:3 view on a wide output. |
| `DKE_EXTENSION=path` | The extension pack to use (default: `extension.pak` in the game folder). |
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

## Extension art

The extension pack (`extension.pak`) holds picture for the bands of some
shots: for each, a strip left and a strip right of the original, 107 x 480
each (the 16:9 band; 16:10 shows their inner 64 columns). A strip has
palette indices in the shot's own palette, and depth on the shot's Z scale,
so actors and particles in a band are hidden behind what is in front of
them there. The pack holds only new pixels. It is made from your copy of the
game, and it is not in the repository. `src/extension.c` reads it, and
`tools/extension_pack.py` documents the format.

### Rebuild a shot from the room's other cameras

A room has several cameras, and one camera often sees what another one's
bands need. `tools/reproject.py` turns every other camera's backdrop into
3D points, using its Z picture for depth, and projects them into the
target camera:

- Z holds about 30 depth levels per shot. The tool reads a level as the
  middle of its step in the engine's depth table (`g_zt`, scene.c).
- The floor is 0 in Z, because it hides nothing. The tool intersects the
  pixel's ray with the floor plane instead. `--floor` gives the plane's
  world y; 6000 fits the bedroom best. Below it the floors of two cameras
  disagree.
- Each camera is first scored against the target where both see the room
  (the mean colour error, |dR| + |dG| + |dB|). A camera that overlaps too
  little to be scored, or scores worse than 40, is left out. The others
  fill the bands best first, pinholes are closed, and what no camera sees
  is grown from around it.

```sh
cd bin/game
DKE_EXTSHOTS=/tmp/ext DKE_NEWGAME=1 DKE_FRAMES=30 ./dke   # every camera of the first room
cd ../..
python3 tools/reproject.py /tmp/ext L01LC0 --floor=6000    # needs numpy
python3 tools/extension_pack.py build bin/game/extension.pak /tmp/ext "L01LC0=reprojected, --floor=6000"
```

`--check` prints each camera's score, and `--holes` leaves what no camera
sees in magenta.

### What the bedroom shows

At 16:9, the share of each shot's bands the other cameras rebuild:

| Camera | Rebuilt | Notes |
|---|---|---|
| 0 | 99% | Camera 1 sees the same wall with a wider lens: a clean result, in the pack. |
| 1 | 71% | The right band is streaked: points that cameras 4 and 5 see at a grazing angle are stretched. |
| 2 | 29% | No camera sees its left side. |
| 3 | 39% | |
| 4 | 70% | |
| 5 | 45% | |
| 6 | 79% | A close shot of the bed: clean, with thin holes at the edges. |

So reprojection alone does a shot well only when another camera sees the
same place from near by. The whole game would also need:

- A test for stretched points: reject a point when its source pixel covers
  more than about 2 pixels of the target.
- Outpainting for what no camera sees, as in Sanitarium's
  `tools/outpaint.py`, with the reprojected parts as fixed guides.
- Bands for the backdrop animations (torches, fires): the bands are still
  pictures.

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

All 16 shots of that run matched in step 1. Anything in the side bands is an
actor or an effect outside the original picture, or extension art.

Long runs are not fully deterministic: fights depend on real time, so two
runs of the same build can drift apart after a few thousand frames, in
either view. Compare frames before the first fight (up to about frame 1200)
when a run drifts.

## Not done yet

- Extension art beyond the bedroom's camera 0 (see "What the bedroom shows").
- Depth in the bands is read by the actor and particle tests, but no
  character has been seen walking behind rebuilt scenery yet.
- Shadows and the room-state pictures (CHANGEPIECE) in the bands: shadows
  stop at the picture's edge, and a shot shown in another state keeps black
  bands.
- A pad button for the toggle, and saving the choice in the options.
- Wide output on Android and the Vita (the code is ready; it has not been
  checked on the devices).
- Windows: no pointer offset and no F6 key, as that platform maps neither.
- An off-screen check: a character waiting just outside the picture is now
  visible in the black band.
