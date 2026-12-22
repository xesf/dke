# Windows 95 and 98

This build is for the systems the original game ran on. It uses the backend of
the modern Windows builds (`src/libsys/platforms/windows.c`), without gamepads:
XInput does not exist there.

## Build

Install [Open Watcom 2.0](https://github.com/open-watcom/open-watcom-v2) in
`~/watcom`, or set `WATCOM`. Python 3 must be on the `PATH`. Then:

```sh
make win9x        # build/win9x/dke.exe
```

Open Watcom's compiler does not take run-time values in array initialisers.
`tools/watcom_src.py` rewrites them in a copy of each source before it is
compiled, and `src/libsys/watcom.h` adds the C library functions it lacks.

## Run

Copy `dke.exe` into the folder of your installed copy of Dark Earth and start
it there. It needs a Pentium, a high colour or true colour desktop of more than
640 x 480, and about 64 MB of memory.
