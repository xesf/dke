# MS-DOS

The DOS build runs in 32-bit protected mode with the DOS/32A extender. The
DOS-specific code is `src/libsys/platforms/dos.c`.

## Requirements

- A Pentium with a floating-point unit. In DOSBox-X at 200,000 cycles, about
  the speed of a Pentium 200, the game draws 14 frames per second. A faster
  processor makes it smoother.
- 64 MB of memory. It starts with 48 MB, but not with 32 MB.
- A video card with a VESA 2.0 BIOS and a 640 x 480 mode with a linear frame
  buffer. On an older card, load a VESA driver such as UNIVBE first.
- For sound, a Sound Blaster 16 and the `BLASTER` variable, for example
  `SET BLASTER=A220 I7 D1 H5 T6`. Without the variable the game runs silent.
- For the pointer, a mouse driver.

## Build

Install [Open Watcom 2.0](https://github.com/open-watcom/open-watcom-v2) in
`~/watcom`, or set `WATCOM`. Python 3 must be on the `PATH`. Then:

```sh
make dos          # build/dos/dke.exe and dos32a.exe
```

The [Windows 95 and 98 notes](../win9x/README.md#build) explain the source
conversion this build shares.

## Run

Copy `dke.exe` and `dos32a.exe` into the folder of your installed copy of Dark
Earth and run `dke`. Every file the engine reads has an 8.3 name.

In DOSBox-X, these settings work:

```ini
[dosbox]
memsize=64
machine=svga_s3
[cpu]
cycles=max
[sblaster]
sbtype=sb16
```

The keys are those of the desktop builds. Gamepads are not read.
