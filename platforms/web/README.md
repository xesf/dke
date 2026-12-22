# Web browsers

The web build is the engine compiled to WebAssembly with Emscripten, and one
page that stores your game files in the browser. The browser-specific code is
`src/libsys/platforms/web.c` and `platforms/web/index.html`. It needs no
special server headers.

## Build

Install [Emscripten](https://emscripten.org) 4.0 or later, then:

```sh
make web          # build/web/: index.html, dke.js, dke.wasm
make web-serve    # the same, served on http://localhost:8080
```

`build/web/` is a static site: copy it to any web host. It holds no game files.

## Import the game

1. Open the page and select **Import game folder…**.
2. Choose the folder of your installed copy of Dark Earth, the one that holds
   `DATAS`.
3. When the import ends, select **Play**.

The page copies the files into the browser's storage (IndexedDB). Nothing is
uploaded. It takes only what the engine reads, about 1 GB with the movies and
560 MB without. Saved games go into the same storage. **Remove game** deletes
both.

## Play from your own server

To play without the import, put the game folder next to the page and list its
files:

```sh
python3 tools/web_index.py build/web/game     # writes game/index.json
```

Then open `http://localhost:8080/?data=game`. The page reads each file when the
engine opens it. Do not put game files on a public site.

## Controls

The keyboard and gamepad controls are those of the desktop builds. On a Mac, X
attacks too, because Ctrl and the arrows belong to the system. Alt+Enter fills
the screen.

## How it works

- The engine keeps its own loops. ASYNCIFY lets `ls_delay` and
  `ls_update_events` give control back to the browser.
- The game does not fit in memory, so each file starts empty with its real
  size. `fopen` is wrapped at link time: it fetches the file first, and the page
  keeps the last 128 MB used.
- A browser page has no threads here. The sound mixer runs one step at each
  event read and delay.
