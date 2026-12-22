# PlayStation Vita

The Vita build stretches the 640 x 480 frame 4:3 into the 960 x 544 screen,
plays sound on one audio port and reads the buttons and the left stick. It
needs a Vita with HENkaku or Ensō.

This build compiles, but it has not been run on a Vita or in Vita3K yet.

## Build

Install [VitaSDK](https://vitasdk.org) in `~/vitasdk`, or set `VITASDK`, then:

```sh
make vita
```

This writes `build/vita/dke.vpk` (title ID `DKE000001`).

## Install

Install the VPK with VitaShell, then copy the game folder (`DATAS`, `SC`,
`BIGANIMS`, `DKE.CFG` and the rest of `bin/game`) to `ux0:data/dke`.

## Controls

| Vita | Use |
|---|---|
| Left stick | Walk and turn; pushed all the way forward, run |
| D-pad | Walk and turn, menu selection |
| Cross | Action, talk, OK |
| Circle | Draw or sheathe the weapon; back in menus and screens |
| Square | Light or Dark mode; in the inventory, objects or weapons page |
| Triangle | Inventory |
| L | Run, sidestep |
| R | Attack, with a direction (Up strikes, Left/Right strike to the sides, Down parries) |
| Right stick | Weapon drawn: strike in that direction (down parries). Otherwise the pointer |
| Rear panel, upper left corner + Cross/Circle/Square/Triangle | Hotkey items 1 to 4 |
| Rear panel, upper right corner + Cross/Circle/Square/Triangle | Hotkey items 5 to 8 |
| Front touchscreen | Pointer: a tap clicks (Othello, brightness, menus) |
| Start | Menu |
| Select | Pause (on release) |
| Select + Start | Debug panel |
| Select + L | Switch the left stick between tank controls and walking the way it points on screen (saved) |

In the Othello game (level 18 inn) the D-pad moves from square to square and Cross plays; on the brightness screen Up/Down pick a slider and Left/Right move it. The touchscreen works on both too.

A new install starts with the alternate combat scheme (R alone turns to the nearest enemy and picks the move); the PERSOS menu switches back to the classic one, where R plus a direction picks the strike.
