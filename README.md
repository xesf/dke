# Dark Earth 

Welcome to the Dark Earth Game Reimplementation.

The main goal of this project is to create a modern and portable engine for the Dark Earth pc game and have a clean codebase for learning purposes. Dark Earth was created by Kalisto Entertaiment in 1997 which is no longer an active business and we believe it is important to preserve the game and its universe and allow it to be played on modern systems by future generations.

Portal: https://dark-earth-game.github.io/portal

![Dark Earth](assets/dark_earth_cover.jpg)

## Status

The project is in its initial stages.

We are currently working on disassembling the game and understanding the game engine and its file formats.

Check the [TODO.md](TODO.md) for more comprehensive list of upcoming features and tasks.

## How to use it

Place the contents of the game folder into the bin folder and run the executable.


## Controls

Arrow keys or WASD move, Shift runs, Space is the action key, `I` opens the inventory, `P` pauses, `C` draws or sheathes the weapon, 1 to 9 pick a hotkey item, Tab switches between Light and Dark mode, Esc returns to the menu, F2 and F3 (macOS) open the save and load screens. Enter or a left click skips the current dialogue line (A on a gamepad, Cross on the Vita). Esc, Enter, Space or a click or tap skips a movie, the intro movies included (A or Start on a gamepad). In the inventory, F1 or Tab switches between the objects and weapons pages (X on a gamepad, Square on the Vita).

Attacks need the weapon drawn (`C`) and the attack key held. The attack key is Ctrl, or `X` on macOS, where Ctrl+arrows are taken by Mission Control. With the default scheme Attack+Up/Left/Right strikes forward/left/right and Attack+Down parries. With the alternate scheme (PERSOS menu) Attack alone turns to the nearest enemy and picks the move. Gamepads share one layout on every platform (Android, the Vita, and on the desktop any pad macOS knows, XInput pads on Windows, evdev pads on Linux): A/Cross acts, B/Circle draws or sheathes (back in menus), X/Square switches Light/Dark, Y/Triangle opens the inventory, L2/R2 (L/R on the Vita) run and attack, the right stick strikes with the weapon drawn, and L1/R1 (the rear panel's upper corners on the Vita) with a face button use hotkey items 1 to 8. L3 (Select + L on the Vita) switches the left stick to walking the way it points on screen, as in later fixed-camera games; the direction holds across camera cuts until the stick is released, and with the weapon drawn the stick returns to tank controls. See [Android](platforms/android/README.md#controls) and [Vita](platforms/vita/README.md#controls).

The debug panel opens with `` ` `` (backquote, macOS) or Select + Start on a gamepad. It pauses the game and switches overlays on and off: floor and obstacles, script zones with their numbers, collision circles, and the script state (room, hero, zone, keys, queued actions). It can also hide shadows, textures, depth occlusion or objects, fix the camera, free the hero from script locks, give every item, and go to any room. Each switch starts from its `DKE_*` variable (`DKE_ZONEDBG`, `DKE_NOSHADOW`, `DKE_NOTEX`, `DKE_NOZ`, `DKE_NOOBJ`, `DKE_NOAUTOCAM`, `DKE_UNLOCK`).

## Compiling

The project tries to be cross-platform with minimal dependencies to facilitate the compilation process on different platforms. Mac OS X and Windows are the main platforms we are targeting.

## Mac OS X/Linux

> make

> make run

## Windows (cross-compiled with mingw-w64)

> make PLATFORM=windows

## Android

> make android-install

Builds `platforms/android/build/dke.apk` with the Android SDK and NDK and installs it with `adb`. Copy the game data to the device as described in [platforms/android/README.md](platforms/android/README.md). On a gamepad: A = Space/Enter, B = `C` (Esc in menus), X = Tab, Y = inventory, L1 = Shift, R1 = Ctrl (attack), L2/R2 = save/load, Start = Esc, Select = pause, right stick = mouse pointer, R3 = left click.

## Releases

GitHub Actions builds macOS (arm64, x86_64), Linux and Windows on every push. To publish a release, rename the `## Unreleased` heading in [CHANGES.md](CHANGES.md) to the version (for example `## 0.1.0 - 2026-11-01`), commit, then push a matching tag:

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
