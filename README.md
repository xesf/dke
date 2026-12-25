# Dark Earth 

Welcome to the Dark Earth Game Reimplementation.

The main goal of this project is to create a modern and portable engine for the Dark Earth pc game and have a clean codebase for learning purposes. Dark Earth was created by Kalisto Entertaiment in 1997 which is no longer an active business and we believe it is important to preserve the game and its universe and allow it to be played on modern systems by future generations.

Portal: https://dark-earth-game.github.io/portal

![Dark Earth](assets/dark_earth_cover.jpg)

## Status

The game plays from a new game to the credits. An automatic player runs the whole story, 511 steps through 41 rooms, to test each change ([tools/story.plan](tools/story.plan)).

[docs/ENGINE_GAPS.md](docs/ENGINE_GAPS.md) lists what the port leaves out on purpose, and [TODO.md](TODO.md) what is left to check.

## Screenshots

| | |
|---|---|
| ![The tavern's bar and stage](assets/screenshots/tavern.jpg) | ![Arkhan in a stone hall with a staircase at night](assets/screenshots/temple.jpg) |
| The tavern | A hall at night |
| ![A guard talks to Arkhan at his door, with a subtitle](assets/screenshots/barracks.jpg) | ![A fight in a dark street of the lower city](assets/screenshots/fight.jpg) |
| The barracks | A Malrot holds Kalhi |
| ![The weapons page of the inventory](assets/screenshots/inventory.jpg) | ![The main menu](assets/screenshots/menu.jpg) |
| The inventory | The main menu |
| ![The game on an iPhone between touch controls](assets/screenshots/ios.jpg) | ![The game in a DOSBox-X window](assets/screenshots/dos.jpg) |
| The iPhone build, with its on-screen pad | The MS-DOS build, in DOSBox-X |

### Debug views

The [debug panel](#debug-panel) draws the engine's own data over the game.

| | |
|---|---|
| ![The debug panel with its list of switches](assets/screenshots/debug-panel.jpg) | ![Coloured outlines of the floor and obstacles in an office](assets/screenshots/debug-floor.jpg) |
| The panel | Floor and obstacles |
| ![Numbered rectangles on the floor of an office](assets/screenshots/debug-zones.jpg) | ![Circles under each character and a box with the script state](assets/screenshots/debug-collision.jpg) |
| Script zones with their numbers | Collision circles and script state |
| ![Floor outlines and numbered zones in a street](assets/screenshots/debug-zones-floor.jpg) | ![A list of the current chapter's steps over the game](assets/screenshots/debug-checklist.jpg) |
| Floor and zones together | Story checklist |

## Platforms

The engine is C99. Each platform has a small backend in `src/libsys/platforms/`.

| Platform | Build | Notes | Tested |
|---|---|---|---|
| macOS | `make` | | whole game |
| Linux, Steam Deck | `make PLATFORM=linux` | needs the X11 headers | in a container |
| Windows, 64-bit | `make PLATFORM=windows` | mingw-w64; needs a processor with AVX2 | under Wine |
| Windows, 32-bit | `make win32` | mingw-w64 | whole game, under Wine |
| Windows 95 and 98 | `make win9x` | [platforms/win9x](platforms/win9x/README.md) | whole game, under Wine |
| MS-DOS | `make dos` | [platforms/dos](platforms/dos/README.md) | in DOSBox-X |
| Web browsers | `make web` | [platforms/web](platforms/web/README.md) | in Chrome |
| Android | `make android` | [platforms/android](platforms/android/README.md) | on a device |
| iOS, iPadOS | `make ios` | [platforms/ios](platforms/ios/README.md) | in the simulator |
| PSP | `make psp` | [platforms/psp](platforms/psp/README.md) | in PPSSPP |
| PlayStation Vita | `make vita` | [platforms/vita](platforms/vita/README.md) | builds only |

## How to use it

You need the files of your own copy of Dark Earth. The engine does not include them.

On macOS, Windows and Linux, put the executable in the folder of the installed game, the one that holds `DATAS`, and run it. When you build from source, put the contents of that folder in `bin/game` and use `make run`. The other platforms' notes say where the files go.

## Language

The sound screen of the menu has the language under the subtitles button: click it, or use Left and Right. It lists the languages whose texts are in your game folder (`DATAS/DIALOGUE`), and the choice is kept in `DKEGAME.CFG`. It changes the subtitles, the item names and the menu pictures. The voices change too when the folder has them (`DIALOG/FR`, for example); otherwise the ones in `DIALOG` play.

Until you choose one, the game uses the language it was installed in (the `DIALOG/US.CHK` file, or `FR.CHK` and so on), then the `Language` line of `DKE.CFG` (0 French, 2 English, 3 German, 4 Italian, 5 Spanish, 6 Japanese), then English.

### Fan translations

Put each translation in its own folder inside `LANG`, next to `DATAS`, with its files laid out as they were released:

```
DATAS/                      the game's own files
LANG/polish/DATAS/DIALOGUE/US/...
LANG/russian/DATAS/DIALOGUE/US/...
```

Each one is then a choice in the list, and the game's own languages stay as they are. While a translation is chosen, the game reads its files first, including the font, pictures and voices it brings, and its own files for the rest. The Czech, Polish, Portuguese and Russian translations are recognised and listed under their own names; any other is listed under the name of its folder (up to 31 characters).

A translation copied over the `US` or `GB` files, as the original game needs, also works.

## Controls

| Key | Gamepad | Use |
|---|---|---|
| Arrows, WASD | Left stick, D-pad | Walk and turn |
| Shift | L2, or the stick pushed all the way forward | Run, sidestep |
| Space | A / Cross | Action, talk; OK in menus |
| `C` | B / Circle | Draw or sheathe the weapon |
| Ctrl (`X` on macOS) | R2 | Attack, with a direction |
| | Right stick | With the weapon drawn, strike in that direction |
| Tab | X / Square | Light or Dark mode; in the inventory, objects or weapons |
| `I` | Y / Triangle | Inventory |
| 1 to 9 | L1 or R1 + face button (items 1 to 8) | Hotkey items |
| `P` | Select | Pause |
| Esc | Start | Menu |
| F2, F3 | | Save, load |
| Alt+Enter | | Full screen (Windows), see below |
| PrintScreen, F12 | | Screenshot, `SCnnnnn.PCX` in the game folder |
| `` ` `` | Select + Start | [Debug panel](#debug-panel) |

**Full screen (Windows).** To start in full screen, add the line `Fullscreen : 1` to `DKE.CFG`, above `CONEX_SAID_END_OF_FILE`. Alt+Enter still switches.

Enter or a left click skips a dialogue line (A on a gamepad). Esc, Enter, Space or a click skips a movie.

**Combat.** Draw the weapon, then hold the attack key. With the classic scheme, Attack + Up, Left or Right strikes in that direction and Attack + Down parries. With the alternate scheme, Attack alone turns to the nearest enemy and picks the move. The PERSOS menu switches between them.

**Left stick.** L3 switches it between tank controls and walking the way it points on screen, as in later fixed-camera games. The direction holds across camera cuts until you release the stick. With the weapon drawn, the stick returns to tank controls.

The handhelds have fewer buttons: see the notes for [Android](platforms/android/README.md#controls), [iOS](platforms/ios/README.md#controls), the [PSP](platforms/psp/README.md#controls) and the [Vita](platforms/vita/README.md#controls).

## Debug panel

The panel opens with `` ` `` (backquote) or Select + Start, and pauses the game. It can:

- show the floor and obstacles, the script zones, the collision circles, the script state (room, hero, zone, keys, queued actions) and the story checklist
- show the frames per second, in the game and the main menu
- hide shadows, textures, depth occlusion or objects
- fix the camera, or free the hero from script locks
- give every item, or go to any room

Some switches can also start on, from environment variables: `DKE_ZONEDBG` (floor and names), `DKE_CHECKLIST`, `DKE_FPS`, `DKE_NOSHADOW`, `DKE_NOTEX`, `DKE_NOZ`, `DKE_NOOBJ`, `DKE_NOAUTOCAM` and `DKE_UNLOCK`.

## Compiling

The desktop builds need only a C compiler and the system's own libraries. The commands are in [Platforms](#platforms); the toolchain of each other platform is in its notes. The output goes to `bin/game/` for `make`, and to `build/<platform>/` for most others.

## Releases

GitHub Actions builds every platform on each push to `main` and each pull request. To publish a release, rename the `## Unreleased` heading in [CHANGES.md](CHANGES.md) to the version (for example `## 0.1.0 - 2026-11-01`), commit, then push a matching tag:

> git tag v0.1.0 && git push origin v0.1.0

The release holds the engine only; players add the files from their own copy of the game.

## Disassembly

In the disassembly folder you will find the IDA Free v8.4 project files for the game. The executable used was the patched version of the game with no CD protection.


## Authors

Refer [AUTHORS.md](AUTHORS.md) file for a full list of contributions on this project.

## Copyright

The intellectual property of Dark Earth universe is currently owned by an unknown French Film Producer, while the game was copyrighted and originaly developed by Kalisto Entertainment in 1997.

## License

Copyright (C) 2025 Dark Earth Game Community

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

Refer [LICENSE](LICENSE) file for full license descriptions.
