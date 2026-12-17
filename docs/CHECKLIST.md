# Playtest checklist

A checklist for playing the game by hand, from a new game to the credits. It follows the route the
story bot plays (`tools/story.plan`), so every step below is known to work in the engine. Tick a
step when it plays as described, and write down anything that looks or sounds wrong.

The bot does not test everything a player sees. It teleports instead of walking, runs without
movies or sound, and runs game time 50 times faster. The **Watch for** lines in each chapter list
what only a person can check there.

For the full story and the alternative routes, see [WALKTHROUGH.md](WALKTHROUGH.md).

## The checklist in the game

The same route is built into the game. Open the debug panel (backquote on the desktop, L3 on a
pad) and switch on **Story checklist**. The current chapter's steps then show in the top-right
corner while you play:

- `+` is a step that is done, `>` is the next step, `-` is a step still to come.
- The heading shows the chapter and how many of the 78 steps are done.

Each step ticks from the game state: an object in the inventory, a character dead, Arkhan's form,
night, or the room you are in. Conversations and the Yong game have no state to test, so they
tick when the next step does. A step that ticks marks every step before it, so after loading a
save the list ticks everything up to where the save is.

Desktop runs can start with the overlay on: `DKE_CHECKLIST=1`. `DKE_CHECKLIST_TRACE=1` logs each
tick and every object, death, form, night and room change; the steps' tests were checked against
a full run of the story bot with it.

## Every chapter

- [ ] Movies play and end cleanly, back into the game or into the next room.
- [ ] Music and sound effects play, and room changes don't cut them off.
- [ ] Dialogue lines show with the right speaker, and Enter skips a line.
- [ ] In a fight, the enemy's damage bar shows for about 2 seconds after each hit.
- [ ] Companions follow on foot, through doors and around obstacles, without getting stuck.
- [ ] Saving at a Sun symbol and loading that save puts you back in the same state.

## 1. Barracks

- [ ] Wake up in the bedroom, get dressed, take the sword. Kalhi's scene plays.
- [ ] Get past Muldar to Provost Dhorkan; he sends you to guard the Council chamber.
- [ ] Cross the platform and the upper square to the temple square, and take your post.
- [ ] The guard opens the gate. The Council scene plays (SC02).
- [ ] Fight the assassin, then the poison scene plays (SC03).

**Watch for:** walking the route without a map; the guard turning you back if you come without the
sword.

## 2. Contaminated

- [ ] Wake in the hospital. Dulnys attacks; kill him.
- [ ] Talk to Thanandar until he tells Phedoria all is well.
- [ ] Take the knife and the gas canister.
- [ ] Father's apartments: take the empty flask, talk to Rylsadhar (Kalhi arrives), take the
      parchment from under the bed.
- [ ] Temple, then the archive: Sesekhan talks, read the parchment, use the mechanism, take the
      metal plate.
- [ ] Barracks: fill the flask at the stohll barrel.
- [ ] Weapons room: take the battle-ax, hold the gourd, talk to Phedoria twice.

**Watch for:** the hospital fight at normal speed (how long it takes, whether hits land).

## 3. Escape

- [ ] Balcony, then Bogdaran's chamber: talk to Bogdaran, take his key from the shelves.
- [ ] Open the chest in the room before his chamber: Bogdaran's old uniform.
- [ ] Prison: kill the jailer, take his weapon and the cell keys from the body.
- [ ] Open Kalhi's cell, talk to her, give her the uniform.
- [ ] Walk back with Kalhi through the hall and the platform to the upper square.
- [ ] Walking toward the platform starts Kalhi's bluff; take the lift down.

**Watch for:** the jailer's scene in the prison. The original script can leave the hero blocked if
you are on the lower floor when the scene ends (see WALKTHROUGH.md). Kalhi following you all the
way to the lift.

## 4. Lower City

- [ ] Danrys sends you to Armal Sadak.
- [ ] On the boat, Malrot throws you out. Danrys then gives you the password.
- [ ] Armal welcomes you. Bet the jailer's weapon and play Yong (Othello); win.
- [ ] Armal tells you what he knows about the Konkalites.

**Watch for:** the Yong board: clicks, pieces flipping, the end of the game.

## 5. Sewers

- [ ] From Armal's passage, jump into the water where there is no barrier.
- [ ] Kill the two Konkalites; search the water for their weapons.
- [ ] Climb to the Konkalite hall.
- [ ] Sordos's apartments: kill Sordos and Thanandar, search both bodies and the shelves.
- [ ] Open the chest with Sordos's key: the proof of Dhorkan's alliance.
- [ ] Back in the hall: take the handle from the barrel, kill the two door guards.

**Watch for:** fighting two opponents at once; the camera in the sewers.

## 6. Traitor

- [ ] Danrys takes the design and the handle; some time later he gives you the flame-thrower.
- [ ] Barracks hall: read Sordos's document and show it to Phedoria. Dhorkan flees.
- [ ] Take the stiletto from Dhorkan's drawer; it opens the wall passage.
- [ ] Laboratory: Rylsadhar dies.
- [ ] Follow the passage to the Lower City. By Armal's, kill the Malrot holding Kalhi; she gives
      you the thunderbolt.
- [ ] Go back up to the temple square, then the Sun God's temple: Thanandar knocks you down.
- [ ] Crypt: Zed corrupts the Heart of Light (SC06). Take his saber, thunderbolt and ammunition.

**Watch for:** the flame-thrower and the thunderbolt firing; Dark mode (Tab) looking right.

## 7. The lights go out

- [ ] Lory, in her office, gives you the bow of the crystal key once you show her the gourd twice.
- [ ] Leaving the temple square for the upper square, night falls.
- [ ] Builders' tower: Bandor gives you crystal part 2 for the design.
- [ ] By Armal's, kill Dhorkan: crystal part 1 and the plate from Before.
- [ ] The plate opens the bunker: the object from Before, the thunderbolt and its ammunition.
- [ ] Barracks prison: kill the guard, open the Konkalite's cell, kill the Konkalite.
- [ ] In Dark mode, hit the bed twice: crystal part 4.

**Watch for:** the night versions of the rooms (lighting, interiors still lit by day).

## 9. Bogdaran

Chapter 8 (outside the city) is optional; the bot skips it.

- [ ] Danrys sends you to Bogdaran. Show him the object.
- [ ] In combat mode, fake one blow (a second blow starts a real fight). Give him the object.
- [ ] Leave the room and come back: he asks for Delia.
- [ ] Tavern: go backstage until the camera shows it; Delia appears. Talk to her twice; she comes.
- [ ] Back in the hall, Maor (now a creature) attacks. Kill him.
- [ ] With Delia following, go back up to the Upper City.
- [ ] Bogdaran oils the object.

**Watch for:** the creature scene in the tavern. In a bot run it hung once, waiting for Delia to
finish walking. Keep Delia close and note whether the scene starts and ends normally. Delia
following you all the way to Bogdaran.

## 10. Explosion

- [ ] Inventory: combine the four pieces into the crystal key.
- [ ] Corridor: two guards gone over to the Darkness attack. Kill them.
- [ ] Father's apartments: the key opens the bedroom wall.
- [ ] Secret laboratory: take both parchments. In Dark mode, hit the table: the large steel key.
- [ ] Upper square: the steel key opens the well grille. Throw in the oiled object and run.
- [ ] The square caves in.
- [ ] Fountain: take the pump blade and fit it on the axle. In Dark mode, jump down the well.

**Watch for:** the explosion: whether you can outrun it on foot.

## 11. The Tomb

- [ ] From the landing, cross the labyrinth floor to the big door.
- [ ] Turn dials 1, 2, 4 and 6, then pull the lever: the door opens.
- [ ] Blades room: duck with Space under each rotating blade, stand up with Space again.
- [ ] Last room: Thanandar charges. Pull the left lever twice (light down) and the right lever twice
      (light up) before he reaches you.
- [ ] SC25: Thanandar explodes.

**Watch for:** the blades. The bot teleports past them, so ducking has never been tested.
Thanandar's charge at normal speed.

## 12. Epilogue

- [ ] The Runka heals Arkhan.
- [ ] Each spot in the room shows a credits page.

## Notes

Write down what went wrong, with the chapter, the room, and what you did just before.
