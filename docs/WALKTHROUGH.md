# Dark Earth walkthrough as an engine test script

Source: the "Dark Earth Solution" by the people at Kalisto Entertainment (condensed; the full text
was supplied by the project owner). Use it as the reference route for headless playthrough tests
(`DKE_AUTOPLAY`, see `src/autoplay.c`) and for manual checks of each chapter.

Controls: `C` draws the weapon, `Tab` switches Light/Dark mode, `Space` jumps, ducks and searches,
`Ctrl` attacks (alternate scheme) or Ctrl+arrows (default). See README.

## Provisional room map

Derived from the personas each level script uses (`src/levels/lieuNN*.c`). Verify before relying on it.

| Level | Evidence | Probable place |
|---|---|---|
| 1 | Kabak, Arkhan 0/1 | Barracks: bedroom, training room |
| 2, 3, 4, 10, 33 | Kalhi 13/33 | Upper Town squares, barracks, platform to the Lower Town |
| 5 | Bogdaran | Bogdaran's chambers (oiler) |
| 6 | Dhorkan, Phedoria | Provost's office |
| 7, 22, 27, 29 | Phedoria, Zed, Lory | Temple, crypt, Lory's office |
| 8, 9, 20, 23 | Guardians | Barracks floors, prison, platform |
| 12, 50 | Bandor, Khorad | Builders' tower |
| 14, 54 | Provider, Malrot | Providers' area |
| 15 | Danrys | Danrys's home (Lower Town) |
| 16, 19 | Maor, Delia | Tavern and backstage |
| 18 | Armal | Armal Sadak's boat (Yong/Othello) |
| 21, 24, 34 | Sunseers, Thanandar, Sordos | Hospital, Sordos's office |
| 25, 46 | Rylsadhar | Father's apartments, secret laboratory |
| 28 | Archivist | Archive room |
| 30, 31, 32 | Konkalites, Gork, Bork | Sewers and Konkalite hideout |
| 36 | Lodar | Ramparts |
| 39 | Leona | Leona's cave |
| 40-44, 51-53 | no persona | Tomb, labyrinth, finale, credits (52) |
| 45 | Delia | Tavern |

## Story route and checkpoints

Each step is a milestone a bot or a tester can check (a script variable changes, an item appears,
a room change happens).

### 1. Barracks
1. Wake up, dress, take the sword. Leave the salt beef on the bedside table (needed later).
2. Train with Zed in the weapons room; Phedoria joins. Leave the axe there.
3. Go downstairs. The provost's door is guarded: be in Light mode and speak to the guard.
4. Provost Dhorkan orders you to guard the Council chamber.
5. Run to the temple of the Sun God (left of the barracks exit). Overhear Lory and Rylsadhar.
6. Join Jedar at the Council entrance with the sword drawn.
7. Cinematic: two councillors and Jedar are killed. Fight the assassin.
8. Cinematic: Lory is attacked; you take a cup of poison; Zed shoots with the Python 357.

### 2. Contaminated
1. Wake in the hospital. Dulnys attacks; kill him and take Thanandar (the weapon). The knife is in
   the other part of the room.
2. Thanandar the Healer enters. Talk to him. Do not go outside until he tells Phedoria all is well.
3. In his laboratory take the gas canister (right) and the knife (left). Save at the Sun symbol.
4. Go to your father's apartments (small square with the fountain). Take the empty flask from the
   shelves in the entrance. Speak to Rylsadhar; Kalhi arrives. Take the document under his bed.
5. Platform guards are watching: use Light mode to talk past them.
6. Temple, Council chamber, staircase on the left, left door: the archivist Sesekan. Examine the
   mirror from Before (right of the door), read the spell book, use the document on the mechanism
   to open the hideout and take the metal plate.
7. Barracks: stohll barrel on the table, fill the empty gourd. Optionally fetch the meat from your
   bedroom. Upstairs take the axe; speak to Phedoria in Light mode without the axe in hand.
8. Go out on the balcony (glass doors behind the staircase).

### 3. Escape
1. Left door: Bogdaran's chamber. Take the copper objects and lead plates, climb, take the key from
   the shelves, open the chest by the door and take Bogdaran's old uniform.
2. Balcony, opposite door: the prison. Kill the jailer, take his weapon and the cell keys.
3. Open the cell: Kalhi. Give her the old uniform.
4. Follow her as a prisoner. When the guard leaves, hide behind the cart in front of the lift, then
   use the console to go down. (Alternative: fight through; collect a spitrod from the platform guard.)

### 4. Lower City
1. Follow Kalhi to Danrys. Talk to him.
2. Cross the square, find the breastplate in the area, save.
3. Leave left, reach the tavern. Watch the show; follow Delia backstage. Give her the mirror from
   Before; she gives the password for Armal Sadak. (Alternative: Danrys gives it after one visit.)
4. Armal's boat (right of the tavern). Speak to him behind the table on the left; play Yong
   (Othello, level 18). Each game costs a weapon whatever the result.

### 5. Sewers
1. At the end of Armal's passage, jump into the water (Space) at the part with no barrier.
2. Combat mode. Kill two Konkalites; search the water for the other two weapons (Space).
3. Staircase, save, watch Sordos's meeting. Kill the approaching Konkalite.
4. Offer the two door guards stohll, or fight. Enter Sordos's apartments.
5. Fight Sordos and Thanandar (no escape). Loot: Sordos's weapon, key, weapon design; Thanandar's
   red key and the potion (save it).
6. Open the chest with Sordos's key: the proof of Dhorkan's alliance.
7. Alternative: skip Sordos and fight Thanandar at the hospital instead (second visit).
8. Special: if a Konkalite beats you after Thanandar's death you are caged; go Dark and rage twice
   to break the door.

### 6. Traitor
1. Search the barrels in the Konkalite hall for the handle.
2. Give Danrys the design and the handle: flame-thrower.
3. Barracks, Dhorkan's door, show the document to Phedoria. Enter the office; Dhorkan flees.
4. Take the stiletto from the left drawer; insert it in the wall opening; the passage stays open.
5. Down the steps: your dying father. Follow the passage to the Lower City.
6. Armal's, turn left to the ramparts: Kalhi. Return to the Upper City by the platform.
7. Temple: Thanandar (2.6 m) beats you; Zed takes the crypt passage. Follow him down.
8. Zed corrupts the Heart of Light and gives you the Tear of Life. Alternative: if Thanandar died
   earlier Zed is in the Konkalite jail; kill him after the scene and your father corrupts the Heart.
9. Dark mode (Tab): loot Zed.

### 7. The lights go out
1. Leave the crypt; Lory and Phedoria. Follow Lory to her office. She holds crystal part 1 (ring).
2. Builders' building: guard in blue (stohll after something salty, or kill him). Lift up.
3. Take the parchment from the workbench, threaten it at a fire: Bandor identifies himself.
   Show him part 1: he gives part 2.
4. Lower City bunker (red cross): fight Dhorkan, loot part 3 and the map from Before.
5. Put the map in the box by the door. Search the bunker: the electronic component, then the gun.
6. Secret passage to Dhorkan's office, then the prison. Kill the guard, open the right cell, kill
   the Konkalite. In Dark mode hit the bed: part 4 falls out. The key is complete.

### 8. Outside (optional)
1. Bunker staircase to the ramparts. Help Lodar against the Konkalite; get the helmet.
2. Sewers ladder with the aqualung. Underwater creature; ammunition under a ribcage.
3. Beach: two Shankreatures (use firearms). Poison in the cave. Cave with the giant snake.
4. Leona's shelter: information on the Tomb. Drinking spring water reduces Darkness (twice per
   life level).
5. Alternative crystal: rough crystal near the snake pond, cut by Danrys (needs the small axe).

### 9. Bogdaran
1. Danrys tells you to ask Bogdaran about the object from Before.
2. Speak to Bogdaran, then fake a hit in combat mode. Give him the object; he asks for Delia.
3. Fetch Delia (she needs you presentable: drink the potion or spring water). Maor attacks at the
   exit; beat him. Return with the lift.
4. Upper City: creatures about. Fight the one in the barracks. Take Delia to Bogdaran's lab.
5. Bogdaran oils the object. Alternative: use the large oil container by the staircase.

### 10. Explosion
1. Father's apartments: two guards attack. Use the crystal key on the bedroom wall lock.
2. Secret laboratory: parchments (Runka tomb, translation). Telescope: Dark mode, hit the table,
   take the hidden key.
3. Main square well: open the grille facing the Builders' tower, throw the object, run without
   turning. The square now has a hole.
4. Fountain: take the pump blade, put it on the propeller axle, go to the other end, Dark mode,
   jump. Crash at the bottom of the well.

### 11. The Tomb
1. Follow the small passage behind you; the labyrinth floor room; the small door on the far side
   closes behind you; the cliff.
2. Return to the big door. Left panel: RUNKA-SUN-PROTECTION. Right panel:
   PLANET-DESTRUCTION-SHANKR. Right lever validates. Save.
3. Labyrinth: keep to the right. Rotating blades: Space to duck, Space again to stand. Save point
   at the end.
4. Thanandar (monster). Stun him with firearms, run to the door, push both levers; left light
   down, right light up, before he reaches you.

### 12. Epilogue
The door opens, Thanandar explodes, the Runka heals Arkhan. Credits (level 52).

## Using this for testing

- Jump straight to a chapter with `DKE_GOTO=<room>:<from>` (the `from` room must link to `<room>`,
  otherwise the entry position and collision toggles differ from a real arrival; level 24 needs
  `from=27`).
- Night-only levels (40, 43, 44, 51) need `DKE_NIGHT=1`.
- Run a bot with `DKE_AUTOPLAY=1 DKE_FASTCLOCK=33 DKE_NOAUDIO=1 DKE_NOMOVIE=1`; add
  `DKE_AUTOPLAY_DBG=1` for walk logs and `DKE_COLLDBG=1` for collision logs.
- Known results (2026-11-21): all 55 levels load and run 20000 frames with the blind bot and no
  crash; the blind bot loops between levels 2 and 3 and cannot follow the story. A route-driven
  bot built from the checkpoints above is the next step.

## Route bot (DKE_AUTOPLAY_ROUTE)

`DKE_AUTOPLAY_ROUTE=1,2,6,8,10,20,27` lists rooms in story order (each once). The bot:

- seeds exits from the level scripts (`src/autoplay_graph.h`: zone n runs trigger n, which calls
  `change_piece(target)`; zones that can reach several rooms are left to be learned);
- spends up to `DKE_AUTOPLAY_BUDGET` tries (default 40) in a route room, then takes the exit to the
  next undone route room; a seeded exit that refuses (story not ready) adds 60 more tries;
- in an off-route room it pokes the nearest zones first and leaves toward the route goal over the
  static room graph.

Route syntax: `room[:tries]`, e.g. `1,2,6:0,8,10:0,20:25,21,22`; `:0` passes through a room (use it
where idle poking angers someone: Dhorkan's office ends the game if you ignore his orders). A zone
whose trigger can reach several rooms is seeded with the route room it can reach.

Status (2026-11-21): with `DKE_AUTOPLAY_BUDGET=8 DKE_AUTOPLAY_ROUTE=1,2,6:0,8,10:0,20:25,21,22` the bot
goes bedroom (1) -> barracks (2) -> provost (6, the orders dialogue matches the walkthrough) ->
platform (8) -> upper square (10) -> temple square (20) -> 21, then loops 20 <-> 21. In level 20 a
guard repeats "Ah! There you are! Go to your post..." until the Lory/Rylsadhar conversation has
happened, and the bot does not know how to trigger it. Training duel (room 7) and Light/Dark mode
are not handled yet. A game-over (GAME END) leaves the bot dead in place; it needs a save/reload.

Why the route bot stopped at room 20: it left the bedroom without the sword (OB38A, weapon 38).
The guard in level 20 opens the gate only for a hero who stands at the post holding it.

## Plan bot (DKE_AUTOPLAY_PLAN)

`DKE_AUTOPLAY_PLAN=tools/story.plan` plays a written list of steps instead of searching. Each line is
`<room> <zone> <how>`: the bot teleports into the zone, faces as told and presses action (or uses an
item), and the step is done when a script variable changes or the room changes. A step that changes
nothing stops the plan with `auto: PLAN step n FAILED` and the plan line, so a blocker shows at once.
The step forms are listed at the top of `src/autoplay.c`. On a pickup the inventory screen opens; the
bot presses Space, which puts the new item in hand, and leaves. It does not press Enter: Enter is
"use", and it runs the item's script (the parchment is read, the flask is drunk). Where the story
needs an item used, the plan says so with a `use:` step.

The bot places the hero where the scripts will see the right zone. The scripts run the trigger of the
first zone that holds the hero, so a step's spot must be in its zone and in no lower one. A persona's
zone moves with it: `talk:<id>` stands beside the persona, inside that zone. The first step in a new
room waits until the room's entry script has finished with the hero.

Status (2026-12-13): `tools/story.plan` covers chapters 1 and 2. From a new
game the bot dresses, has the Kalhi scene, takes the sword, gets past Muldar to the provost, crosses
the platform and the upper square, and takes its post in the temple square. The guard opens the gate,
the Council scene plays (SC02, the assassin fight, SC03), and the hero wakes contaminated in the
hospital (level 24, hero 2). The bot kills Dulnys and talks to Thanandar (the cure, the crypt,
Phedoria at the door). It takes OB91A and the gas canister OB86, leaves through the corridor (23), and
goes to the father's apartments (25). There it takes the empty flask and talks to Rylsadhar (Kalhi
arrives; "meet me at the Archivist's"), and it takes the parchment from under the bed. It crosses the
upper square and the temple square into the temple (27) and the archive (28). Sesekhan talks, the
parchment is read, and the mechanism opens the hideout; the metal plate OB03A is taken. Back at the
Guardians' house (8) the empty flask is filled at the stohll barrel (OB77B becomes the gourd OB24B).
In the weapons room (7) the bot takes the battle-ax, puts the gourd in hand and talks to Phedoria
twice: the end of chapter 2. Chapter 3 so far: from the hall (2) the bot goes to the balcony (3),
then to room 45 and Bogdaran's chamber (5). It talks to Bogdaran, takes his key from the shelves
(OB16) and opens the chest in 45 with it (Bogdaran's old uniform, OB01). In the prison (4) it kills
the jailer and takes the cell keys (OB89) and his weapon (OB26) from the body. It opens Kalhi's
cell, talks to her and gives her the old uniform. With Kalhi "escorting" Arkhan as her prisoner
it goes back through the hall (2) and the platform (8) to the upper square (10). There, walking
toward the platform starts Kalhi's bluff (she sends the guard to Dhorkan), and the lift (zone 7,
facing 0x4650) takes them down to room 14: "Come on, we're going to see Danrys!" Danrys (15) sends Arkhan to
Armal Sadak. On the boat (18) Malrot throws him out; Danrys then gives him the password, and
Armal welcomes him and challenges him to a game of Yong. With the jailer's weapon (OB26B) as
the stake, Armal sits him at the table; the bot's side of the board searches with alpha-beta and
wins, and Armal tells what he knows of the Konkalites. The plan saves before the game (slot 99).
Chapter 5: from Armal's passage (48) the bot jumps into the water (zone 30) into the sewers (30),
kills the two Konkalites there and climbs to the Konkalite hall (31). It walks into Sordos's
apartments (34), kills Sordos and Thanandar, searches both bodies and the shelves, and opens the
chest with Sordos's key (OB15): the proof of Dhorkan's alliance (OB49A). Back in the hall it takes
the handle from the barrel (OB09A) and kills the two door guards. Saves: after the Yong game
(slot 89), in the hall (88, 85) and in Sordos's apartments (87, 86).
Chapter 6: Danrys takes the diagram and the handle and, 300 s later, hands over the flame-thrower
(OB06). In the barracks hall the bot reads Sordos's document and shows it to Phedoria; Dhorkan
flees. The stiletto from his drawer opens the wall passage to the laboratory (46), where Rylsadhar
dies. The passage leads to the Lower City; by Armal's the bot kills the Malrot holding Kalhi (she
gives the thunderbolt, OB32A) and goes back up to the temple square. The Thanandar scene is not in
the temple (27) but in the Sun God's temple (21), whose entry sets V_GUARD_FIGHT_DONE = 1 once the
father is dead. Thanandar knocks Arkhan down and leaves; in the crypt (22) Zed corrupts the Heart of
Light (SC06) and the bot takes his saber, thunderbolt and ammunition. Saves 84 to 77 on the way.
Chapter 7: Lory (29) gives the bow (OB02) after the gourd is shown twice; in the Builders' tower
Bandor gives crystal part 2 (OB12) for the diagram; Dhorkan dies by Armal's (49) with part 1 (OB18)
and the plate from Before, which opens the bunker (13): the object from Before (OB41A), the
thunderbolt and its ammunition. In the barracks prison (4) the bot kills the guard, opens the
Konkalite's cell with his keys, kills the Konkalite and, in Dark mode (`mode:0`), hits the bed twice:
part 4 (OB19A).
Chapter 9: Danrys sends Arkhan to Bogdaran (5). The bot shows him the object, feints one blow
(`strike:8`; a second blow is a real fight), gives him the object, leaves the room so he can study it
and comes back: he asks for Delia. In the Silver Reed (16) Delia appears once the camera shows the
backstage (stand in zone 19, camera 4). She agrees to come; back in the hall Maor, now a creature
(persona 90), attacks and dies. With Delia following, the bot climbs to the Upper City; Bogdaran
oils the object (OB40). Saves 69 to 59 on the way.
Chapter 10: the inventory screen (`inv` step) combines the four pieces into the key (OB75). Two
guards gone over to the Darkness attack in the corridor (23); the key opens the bedroom wall in the
father's apartments (25). In the laboratory (26) the bot takes both parchments and, in Dark mode,
hits the table for the large steel key (OB96). In the upper square (10) that key opens the well
grille; the oiled object goes in and the hero must be more than 500 away when it goes off: the
square caves in (51). The pulley blade lies in the fountain (23); fitted on the axle, it lets the
hero jump down the well in Dark mode into the Tomb (40).
Night falls in chapter 7, when the hero leaves the temple square (20) for the upper square after
Lory (SC10, DIVERS 14): from then on the rooms with a night set (N%02d.DAT) load it and the
interiors load their day files. The savegame keeps the letter (byte_4B71F0), so a run resumed from
a save made before that fix plays by day; the night saves are 74 (just before nightfall) and 69 to 46.
Chapter 11: from the landing (40) through the labyrinth floor (41) to the big door (42). Of its six
dials, 1, 2, 4 and 6 are turned (zones 2, 3, 7, 5) and the lever validates (L42_GATE_OPEN). The
blades' room (44) kills a standing hero within 100 of a blade (Space ducks); the bot's steps
teleport to their zone, so it never meets one. In the last room (43) Thanandar charges; the plan
leaves him alone (`ignore:40`) and pulls the left lever twice (down) and the right lever twice
(up). The levers keep their state in DLL globals, not in the script variables, so those steps are
`p<heading>` (press once: done when the press queued script actions). SC25: Thanandar explodes.
Chapter 12: in room 52 the Runka has healed Arkhan (persona 0, no Darkness); each spot in the room
shows a credits page. Saves 48 (big door), 47 (blades), 46 (epilogue).
Run:

    cd bin/game && DKE_AUTOPLAY=1 DKE_AUTOPLAY_PLAN=../../tools/story.plan DKE_FASTCLOCK=50 \
        DKE_NOAUDIO=1 DKE_NOMOVIE=1 DKE_NEWGAME=1 ./dke

The plan plays the whole game in one run, from a new game to the credits in room 52: 511 steps,
152 room changes, 41 rooms. Add `DKE_AUTOPLAY_QUIT=1` to quit 3 s after the plan completes or
fails, and `DKE_FRAMES=5000000` so the frame limit does not end the run first.

A run from a new game takes about 20 minutes to reach chapter 3. A `save:<slot>` step writes a
savegame; `DKE_LOADGAME=<slot>` (with `DKE_NEWGAME=1`) starts from it, and `DKE_AUTOPLAY_FROM=<line>`
starts the plan at that line. The plan saves in room 45 (slot 91) and in the prison (slot 92).

The prison has a script race in the original LIEU04 (0xA54F, 0xAA5D). The jailer's scene starts when
the hero passes X -2000, which is on the lower floor. It ends with `MODIFYVAR` (approach = 1) and
then `BLOQUE 0`, one per frame. The next tick, the approach trigger sees a hero below Y -200 and
resets pile 1 (`SELECTPILE 1,2`), which drops the `BLOQUE 0`; the hero stays blocked while the fight
starts. The bot steps around it: it goes down (`lift:`), comes back up the stairs while the jailer
talks, and goes down again when the scene is over.
