# iOS and iPadOS

The iOS build runs the engine on its own thread while UIKit keeps the main
one. The iOS-specific code is `src/libsys/platforms/ios.m`. The app needs iOS
15 or later.

## Build

You need a Mac with Xcode.

```sh
make ios-sim      # build/ios-sim/DKE.app, for the simulator
make ios          # build/ios/dke.ipa, for devices, unsigned
```

If `xcode-select -p` prints the Command Line Tools folder, set
`DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer` first.

## Install

The IPA is not signed. A sideloading tool such as AltStore or Sideloadly signs
it with your own Apple ID when it installs it.

## Install the game data

1. Start the app once. It says that it needs the game files.
2. In the Files app, open **On My iPhone** (or **iPad**) › **Dark Earth**.
3. Copy the folder of your installed copy of Dark Earth there. The folder must
   hold `DATAS`.
4. Go back to the app and select **Look again**.

Saved games are in the `save` folder of that game folder.

## Controls

| On screen | Use |
|---|---|
| Stick | Walk and turn; pushed all the way forward, run |
| A | Action, talk, OK |
| B | Draw or sheathe the weapon; back in menus |
| X | Light or Dark mode |
| Y | Inventory |
| Run | Run, sidestep |
| Attack | Attack, with a direction on the stick |
| 1-4, 5-8 | Hold, then A, B, X or Y: hotkey items |
| Pause, Menu | Pause, menu |
| A tap on the picture | Mouse click |

A game controller uses the layout in the [main README](../../README.md#controls),
and hides the on-screen pad while it is connected. A hardware keyboard has the
desktop keys.

A new install starts with the alternate combat scheme: Attack alone turns to
the nearest enemy and picks the move. The PERSOS menu switches it.
