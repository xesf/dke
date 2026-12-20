# Android

The Android build runs the same engine as the desktop builds. The
Android-specific code is `src/libsys/platforms/android.c`, which implements the
`ls_*` functions of `src/libsys/system.h`. The app is one `NativeActivity`:
there is no launcher screen, and the game data is copied to the device with
`adb` or over USB.

The APK needs Android 8.0 (API 26) or later. It contains `arm64-v8a` (phones,
tablets, handhelds) and `x86_64` (emulators, Chromebooks) libraries.

## Build

You need the Android SDK with an NDK, build-tools and a platform installed, a
JDK, CMake and Ninja. The build uses the SDK's command-line tools directly, so
it does not need Gradle or Android Studio:

```sh
export ANDROID_HOME=~/Library/Android/sdk     # or wherever the SDK is

make android                  # → platforms/android/build/dke.apk
make android-install          # builds, then adb install -r
make android-clean
```

`make android` runs `platforms/android/build.sh`. That script does four steps:

1. It compiles `libdke.so` for each ABI with the NDK's CMake toolchain.
2. It compiles `GameActivity.java` with `javac` and `d8`.
3. It links the manifest with `aapt2`.
4. It aligns the APK and signs it with `apksigner`.

The app icon is the game's own logo (`DATAS/MENUS/DKELOGO.CIF`) when the
build finds the game data in `bin/game`, or in the folder that `DKE_GAME_DIR`
names. `tools/android_icon.py` decodes it at build time, so the game's art is
never committed. Without the game data, the build uses the drawn icon in
`res/`.

To build one ABI only, set `ABIS`, for example `ABIS=arm64-v8a make android`.

To sign with a release key, set `ANDROID_KEYSTORE`, `ANDROID_KEYSTORE_PASS` and
`ANDROID_KEY_ALIAS`. Without them, the script makes a debug key in `build/`.
An APK signed with one key cannot update an install signed with another.

## Install the game data

Install the APK first. Then copy the game folder into the app's folder on the
device:

```
/sdcard/Android/data/io.github.xesf.dke/files/
    DKE.CFG
    DKEGAME.CFG
    TRADUC.TXT
    anm/  biganims/  datas/  dialog/  help/  objets/  persos/  sc/  wav/  save/
```

With `adb`, from the game folder:

```sh
D=/sdcard/Android/data/io.github.xesf.dke/files
adb shell mkdir -p $D
for f in DKE.CFG DKEGAME.CFG TRADUC.TXT anm biganims datas help objets persos wav save sc dialog; do
    adb push "$f" $D/
done
```

The data is about 2.1 GB; `dialog/` (the voices) is 1.6 GB of it. The
installer files, `REDIST/` and the `.EXE` and `.DLL` files are not needed.
Saved games and settings are written to the same folder, and uninstalling the
app deletes them.

## Controls

| Gamepad | Use |
|---|---|
| Left stick | Walk and turn; pushed all the way forward, run |
| D-pad | Walk and turn, menu selection |
| A | Action, talk, OK |
| B | Draw or sheathe the weapon; back in menus and screens |
| X | Light or Dark mode; in the inventory, objects or weapons page |
| Y | Inventory |
| L1 + A/B/X/Y | Hotkey items 1 to 4 |
| R1 + A/B/X/Y | Hotkey items 5 to 8 |
| L2 | Run, sidestep |
| R2 | Attack, with a direction (Up strikes, Left/Right strike to the sides, Down parries) |
| Right stick | Weapon drawn: strike in that direction (down parries). Otherwise the pointer |
| Left stick press (L3), or Select + L2 | Switch the left stick between tank controls and walking the way it points on screen (saved) |
| Right stick press (R3) | Left click: click, skip a dialogue line |
| Start | Menu |
| Select | Pause (on release) |
| Select + Start | Debug panel |

The layout is shared with the Vita (`src/libsys/pad.c`). In the Othello game (level 18 inn) the D-pad moves from square to square and A plays; on the brightness screen Up/Down pick a slider and Left/Right move it. A new install starts with the alternate combat scheme (R2 alone turns to the nearest enemy and picks the move); the PERSOS menu switches back to the classic one, where R2 plus a direction picks the strike. Save and load are in
the Start menu. A touch on the screen moves the mouse to that point, and a tap clicks it, for
the menus. Back is Esc. A keyboard works as on the desktop.

## How it works

- **Entry:** `android_main` runs on the `native_app_glue` thread. It changes to
  the data folder, waits for a window and calls the engine's `main()`, which
  is compiled as `dke_main`. The engine keeps its state in globals, so the app
  leaves with `_exit` and every start is a fresh process.
- **Events:** `ls_update_events` drains the looper. While the app is in the
  background it blocks, so the game is paused.
- **Video:** the window buffer is 480 lines tall with the screen's aspect
  ratio. The 640 x 480 frame goes in the middle, and the compositor scales it
  to the screen. On a 1280 x 960 screen that is exactly 2x.
- **Audio:** the engine pushes 16-bit PCM into a ring buffer, and an AAudio
  callback drains it.
- **Log:** `stdout` and `stderr` go to logcat with the tag `dke`
  (`adb logcat -s dke`).
