# Wide view

Dark Earth draws every room as a fixed 640 x 480 camera shot. The port can
show the rooms wider than that, and switch between the wide view and the
original 4:3 view at any time.

This is work in progress:

1. The engine (done): the wide frame and the toggle work. The side bands are
   black unless the extension pack has picture for the shot.
2. One room (done): the bands of the bedroom's seven shots are rebuilt from
   the room's other cameras, and what no camera sees is inpainted. See
   "Extension art" below.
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

### Make a room's art

Two passes for each shot, then the pack. `tools/extension_recipes.txt`
holds each shot's options for both passes, and `tools/extension_build.py`
runs them and builds the pack:

1. **Reproject** (`tools/reproject.py`, numpy): rebuild what the room's
   other cameras see.
2. **Inpaint** (`tools/inpaint.py`, torch and diffusers): fill what none
   of them sees.

```sh
cd bin/game
DKE_EXTSHOTS=/tmp/ext DKE_NEWGAME=1 DKE_FRAMES=30 ./dke   # every camera of the first room
cd ../..
PY=../sanitarium/.venv-outpaint/bin/python                 # any Python with numpy, torch, diffusers
$PY tools/extension_build.py tools/extension_recipes.txt /tmp/ext bin/game/extension.pak
```

A recipe line is the shot, `tools/reproject.py`'s options, `|`, then
`tools/inpaint.py`'s options. Each line goes into the pack as the shot's
record. Name shots after the pack path to remake only those.

For a new shot, try several seeds, look at them, and put the best in
its recipe:

```sh
$PY tools/reproject.py /tmp/ext L01LC2 --floor=6000
$PY tools/inpaint.py /tmp/ext L01LC2 --strength=0.6 --seeds=1,2,3,4,5,6
# /tmp/ext/L01LC2.wide.seeds.png: the bands of each seed, left to right
```

### Many rooms

`tools/extension_batch.py` does the same for many rooms, a shot at a
time, and can be stopped and run again at any point:

```sh
python3 tools/extension_batch.py capture bin/game /tmp/ext          # every room's cameras, about 1.5 min
$PY tools/extension_batch.py run /tmp/ext L10L L26L --until=07:00   # rooms (or shots); all when none
$PY tools/extension_batch.py review /tmp/ext                       # /tmp/ext/review/index.html
$PY tools/extension_batch.py pick /tmp/ext tools/extension_recipes.txt /tmp/picks.txt
$PY tools/extension_build.py tools/extension_recipes.txt /tmp/ext bin/game/extension.pak
```

- `capture` starts `./dke` once per room and light (`DKE_GOTO`,
  `DKE_NIGHT`, `DKE_EXTSHOTS`), and puts back `DKEGAME.CFG` after.
- `run` finds each room's floor height (`--findfloor` below), then
  reprojects and inpaints each shot with seeds 1, 2 and 3, or only seed 1
  when other cameras rebuild 90% of its bands. A shot they rebuild less
  than 10% of is drawn at strength 1.0 from its own prompts (see
  "Invented bands" below), and skipped while it has none; the others use
  the shared prompt at 0.6. It runs as a macOS
  background task (`taskpolicy -b`; `nice 19` elsewhere) with numpy and
  torch on 2 threads; `--fast` runs at normal priority.
- CLIP (`openai/clip-vit-large-patch14`) puts each shot's seeds in order:
  how much each band tile looks like some part of the original. This is a
  first sort and nothing more. On the bedroom, the seed picked by eye came
  first or second in 3 of 6 shots.
  `/tmp/ext/review/NAME.png` shows the seeds' bands, first-sorted on the left.
- `review` writes a page with each done shot's seeds whole, side by side.
  Click the best one, or "none" to leave the shot's bands black; the page
  keeps the picks in the browser and lists them as `NAME SEED` lines to
  save as a picks file.
- `pick` adds a recipe line for each new shot: with a picks file, only the
  shots in it, with the picked seed ("none" adds a comment that keeps the
  shot out); without one, the first-sorted seed for every shot.
  Change the seeds you disagree with. `extension_build.py` then uses the
  pictures `run` made instead of making them again.

`--findfloor` (`tools/reproject.py SHOTS L01L --findfloor`) tries floor
heights below the lowest camera and keeps the one where the cameras'
floor pixels agree best in colour. It refuses one with a mean error above
40. On the bedroom it finds 6476; 6000 was set by hand from two cameras.

The models are the ones Sanitarium uses (LaMa `fashn-ai/LaMa`, SDXL
`diffusers/stable-diffusion-xl-1.0-inpainting-0.1`), so its
`.venv-outpaint` and model cache serve both projects. A shot takes about
3 s with LaMa alone and 30 s with SDXL on an Apple M-series Mac.

### Reprojection

Every other camera's backdrop becomes 3D points, with its Z picture for
depth, projected into the target camera:

- **Depth.** Z holds about 30 levels per shot. A level is read as the
  middle of its step in the engine's depth table (`g_zt`, scene.c). The
  depth is then smoothed within each surface (`--smooth`, 6 px; Z values
  at most 8 apart count as one surface). Without it a smooth wall
  reprojects as terraces that shear at every step.
- **Floor.** The floor is 0 in Z, because it hides nothing. The tool
  intersects the pixel's ray with the floor plane instead. `--floor`
  gives the plane's world y; 6000 fits the bedroom best (the floors of
  cameras 0 and 1 agree best there).
- **Stretch.** A source pixel is dropped when its neighbours on the same
  surface land more than 6 px apart in the target (`--stretch`). That is
  a surface the source sees at a grazing angle: it would streak.
- **Choice.** Each camera is scored against the target where both see the
  room (the mean colour error, |dR| + |dG| + |dB|). A camera that overlaps
  too little to be scored, or scores worse than 40, is left out. The
  others fill the bands best first. Pinholes are closed, and scattered
  bits (less than half of the 9 x 9 around them rebuilt) are dropped: they
  guide nothing. `--open=R` also drops rebuilt pieces narrower than
  2R+1 px. Use it for a shot whose band is mostly long thin streaks of a
  wall another camera sees nearly edge-on (the bedroom's camera 2). Elsewhere
  it drops real scenery, such as camera 3's torch, and SDXL invents
  something in its place.

- **Alignment at the joins.** Even so, a camera's points can land several
  px off (the bedroom's camera 1 put camera 0's left moulding 10 px too
  high). Each camera's layer also lands inside the original, which is the
  truth: row by row, the offset (up to 16 px each way) that best matches
  the original over its columns 12 to 60 from the join moves the band.
  The move is kept only if it also improves the 12 columns right at the
  join, which the fit does not see. It is refused where the rows' offsets
  differ by more than 8 px (a guess, not a measure) or there is too little
  detail to tell (`--noalign` turns it off).
- **Detail.** A camera that sees the band's part of the room at a lower
  resolution leaves the band soft and blocky. The band is softened a
  little (the blocks go) and takes the original's own fine grain,
  mirrored across the join, until its level of detail matches the
  original's next to the join (`--nodetail` turns it off).

`--check` prints each camera's score. `--holes` shows what is left in
magenta.

### Inpainting

`tools/inpaint.py` keeps the original 640 columns and the reprojected
pixels as they are, as guides:

1. LaMa fills every hole at 1x. It carries the lines and edges on.
2. With `--strength`, SDXL redraws the large holes (70% of the 21 x 21
   around a pixel is hole) at 2x from LaMa's fill, for texture: LaMa alone
   leaves smooth patches. Small gaps between reprojected parts keep LaMa's
   fill, which follows the parts around them. The picture is mirrored out
   48 px on every edge for SDXL and cut back after: SDXL draws pale blocks
   along the edges of its canvas. What SDXL draws depends on `--seed`: one
   seed invents a pale post, another a plain alcove. `--seeds` makes
   several to choose from.
3. Each side's new pixels take the mean and spread of each channel of the
   known pixels on that side. SDXL draws in its own, greyer colours.
4. The new pixels take the original's grain, as the reprojected ones do:
   SDXL at 2x, scaled down, is soft.
5. Row by row, the colour difference at the join is spread into the band
   over about 12 px, so no line shows where the band meets the original.

The holes' depth is grown from around them, so a character there is
hidden by what is in front of the nearby rebuilt scenery.

### The bedroom

At 16:9, the share of each shot's bands that reprojection rebuilds; the
rest is inpainted:

| Camera | Rebuilt | Notes |
|---|---|---|
| 0 | 99% | Camera 1 sees the same wall with a wider lens. |
| 1 | 41% | |
| 2 | 11% | No camera sees its left side: the band is SDXL's. `--open=5`. |
| 3 | 22% | |
| 4 | 54% | |
| 5 | 38% | |
| 6 | 70% | A close shot of the bed. |

All seven read as one room in play. Looked at closely (1:1 and 2x, in
the shot's palette), the reprojected parts hold up: aligned at the join
and with the original's grain. Where SDXL made most of a band, the result
is only as good as the seed. Each shot's seed was picked from six. With
its seed, camera 2's left band is an arched alcove with a sconce, and its
right band carries the plaster on. Still weak: camera 1's right band
(rough rebuilt pieces) and camera 4's right band (an orange shape that is
nothing in particular).

### The trial: rooms 10 and 26

Rooms 10 (10 cameras by day, 8 by night) and 26 (2 cameras) were run in
batch. In neither does reprojection rebuild anything:

- Room 10 is an outdoor square. Its Z picture covers only what actors
  pass behind (the gazebo, the lamp posts, the railings): ground,
  buildings and sky are all 0, so they take the floor's place, and every
  camera scores an error of 89 to 134 against the others. No floor height
  agrees (best error 78 by day, 59 by night). Its bands are all SDXL's,
  with the bedroom's indoor prompt, and they look it: smeared shapes and a
  repeated texture.
- Room 26's two cameras score 51 and 56: left out. Its picture is dark,
  so the SDXL bands pass in play.

Over the whole game (331 shots with a camera), the share of each picture
with Z 0:

| Z 0 share | Shots |
|---|---|
| under 30% | 72 |
| 30 to 50% | 94 |
| 50 to 70% | 73 |
| 70 to 90% | 68 |
| 90% or more (5 with no Z picture) | 24 |

Six of the bedroom's seven shots are under 50% (camera 6 has no depth).
So about half the shots are like the bedroom, where reprojection does
most of the work. The other half are like room 10: their bands would be
SDXL's alone, and need a prompt of their own to be worth showing (see
"Invented bands" below). A shot left out of the pack shows
black bands, so the pack can hold only the shots that hold up.

Time: a shot with three SDXL seeds takes about 125 s at normal priority
and 220 s as a background task, on an Apple M-series Mac (CPU 20% on
average; the GPU does the work). The whole game is about 12 hours at
normal priority, or 20 hours in the background.

### Invented bands: a prompt per shot

The first full run used one prompt for every shot (`PROMPT` in
`tools/inpaint.py`: "dark fantasy interior, rough plastered stone
walls ...") at strength 0.6. Where nothing is rebuilt, every band came out
as the same vertical slab of rough stone, whatever the room held: at 0.6
SDXL keeps the shape of LaMa's smear and only changes its surface, and
the words give it nothing but stone. Sanitarium avoided this by writing
the words for each of its 28 shots, often for each side.

`tools/extension_prompts.txt` does the same here. One line per side:

```
L09LC0 left: dark cellar, rough mossy rock wall, an iron wall lamp, worn flagstone floor, dim greenish light
L09LC0 right: dark cellar, rough mossy rock wall, a brass oil lamp, a wooden chest with iron bands, worn flagstone floor
```

A shot with lines there has each band redrawn on its own: a crop of the
band and 256 original columns, with that side's words. Tested on eight
shots of rooms 2 to 10:

- At 0.6 and 0.8 the words barely show: the slab stays.
- At 1.0 the bands carry the room on: the banners of `L07LC2`, the chest
  of `L09LC0`, a building and the brass arch on either side of `L10LC0`.
  Each shot has at least one seed of the three that holds up.
- At 1.0 on a shot that is 40% rebuilt (`L08LC0`), SDXL fills the gaps
  between rebuilt parts in patches of its own colours. Mixed shots keep
  the shared prompt at 0.6 (`--shared-prompt`).
- The words are taken literally. "Stone wall" gives stone blocks, and
  "stained glass" gave a decorative border, so the words name the surface
  that is there: rough ochre plaster, mossy rock.

Three fixes at the join came with it:

- The mask takes in 24 original columns, so SDXL draws across the join
  instead of starting a new panel at it; only the band is kept.
- A large hole stops a few columns short of the join, and those kept
  LaMa's fill, which the colour match then pulled almost black. The 20
  band columns next to the join are redrawn too, in rows with a large hole.
- The detail step saw SDXL's copy of the original columns, not the
  original, and put a bright line at the join. It now sees the original.

Of the 331 shots, 267 rebuild less than 10% and need words: 57 in rooms 1
to 10, 210 in rooms 11 to 52.

Three pictures have no camera to go with them (`L08LC6`, `L15LC4`,
`L15NC4`): `capture` saves the picture but no `.cam`, and `run` skips
them.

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

- Extension art beyond the bedroom (see "Make a room's art").
- The bands are still pictures: a torch or fire rebuilt in a band does not
  move as the backdrop animations do.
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
