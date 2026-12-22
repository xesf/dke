# PlayStation Portable

The PSP build scales the 640 x 480 frame to the middle of the 480 x 272 screen
and reads the buttons and the analog stick. The PSP-specific code is
`src/libsys/platforms/psp.c`.

It needs custom firmware and a PSP-2000 or later: the engine and its data do not
fit in the 32 MB of the first PSP.

This build has run in the PPSSPP emulator, not yet on a PSP. In PPSSPP a busy
room draws at about 19 frames per second. A real PSP will be slower, because the
emulator does not count the time the processor waits for memory.

## Build

Install the [pspdev toolchain](https://pspdev.github.io) in `~/pspdev`, or set
`PSPDEV`, then:

```sh
make psp          # build/psp/DKE/EBOOT.PBP
```

## Install

1. Copy the `DKE` folder to `PSP/GAME/` on the Memory Stick.
2. Copy the contents of the folder of your installed copy of Dark Earth
   (`DATAS`, `DIALOG`, `SC`, `DKE.CFG` and the rest) next to `EBOOT.PBP`.

The folders that the game reads take about 1 GB. You can leave out `SC`, the
movies, to save 440 MB.

## Controls

| Button | Use |
|---|---|
| Analog stick | Walk and turn; pushed all the way forward, run |
| D-pad | Walk and turn, menu selection |
| Cross | Action, talk, OK |
| Circle | Draw or sheathe the weapon; back in menus |
| Square | Light or Dark mode |
| Triangle | Inventory |
| L | Run, sidestep |
| R | Attack, with a direction |
| Select + face button | Hotkey items 1 to 4; with R held too, 5 to 8 |
| Start | Menu |
| Select | Pause (on release) |
| Select + Start | Debug panel |
| Select + L | Switch the stick between tank controls and walking the way it points on screen (saved) |

A new install starts with the alternate combat scheme: R alone turns to the
nearest enemy and picks the move. The PERSOS menu switches it.

## Test settings

The PSP has no environment variables. The `DKE_*` test variables go into a file
named `dke.env` next to `EBOOT.PBP`, one `NAME=value` per line. `DKE_LOG=log.txt`
writes the engine's messages to that file.
