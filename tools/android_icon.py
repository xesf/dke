#!/usr/bin/env python3
"""Draws the Android launcher icon of the Dark Earth port.

Two kinds, both in pure Python with no imaging libraries:

    python3 tools/android_icon.py
        The default icon in git: an eclipsed sun with a burning corona over a
        dark, broken horizon, the "dark earth" of the title. Original art, no
        game assets. Writes platforms/android/res/.

    python3 tools/android_icon.py --logo <DKELOGO.CIF> --out <res dir>
        The game's own logo (DATAS/MENUS/DKELOGO.CIF from the player's copy),
        decoded and laid out as the icon. platforms/android/build.sh does this
        at build time when it finds the game data, so the logo never goes into
        git.

It writes the legacy icon (mipmap-*/ic_launcher.png, rounded square) and the
adaptive icon's background layer (mipmap-*/ic_launcher_background.png, full
bleed, 108 dp) used by mipmap-anydpi-v26/ic_launcher.xml.
"""

import argparse
import math
import os
import struct
import zlib

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "platforms", "android", "res")
DENSITIES = {"mdpi": 1.0, "hdpi": 1.5, "xhdpi": 2.0, "xxhdpi": 3.0, "xxxhdpi": 4.0}
SS = 4  # supersamples per axis


def mix(a, b, t):
    t = 0.0 if t < 0 else 1.0 if t > 1 else t
    return tuple(a[i] + (b[i] - a[i]) * t for i in range(3))


def ridge(x, seed, amp, base):
    """A jagged horizon line: a few octaves of sines."""
    y = base
    for k, (f, a) in enumerate(((3.1, 1.0), (7.3, 0.45), (17.9, 0.2), (41.0, 0.08))):
        y += amp * a * math.sin(x * f * math.pi + seed * (k + 1) * 1.7)
    return y


SKY_TOP = (0.22, 0.03, 0.02)
SKY_LOW = (0.80, 0.27, 0.06)
GOLD = (1.00, 0.86, 0.45)
FLAME = (1.00, 0.45, 0.08)
DISC = (0.06, 0.025, 0.02)
FAR = (0.24, 0.07, 0.03)
NEAR = (0.07, 0.03, 0.02)

SUN_X, SUN_Y, SUN_R = 0.5, 0.47, 0.175


def art(u, v):
    """Colour at (u, v) in [0, 1]^2 of the visible square, y down."""
    c = mix(SKY_TOP, SKY_LOW, (v - 0.05) / 0.65)

    dx, dy = u - SUN_X, v - SUN_Y
    d = math.hypot(dx, dy)
    th = math.atan2(dy, dx)
    if d > SUN_R:
        rays = 1.0 + 0.45 * math.cos(12 * th) * math.cos(5 * th + 0.6)
        g = math.exp(-(d - SUN_R) / (0.055 * rays))
        c = mix(c, FLAME, g * 0.9)
        c = mix(c, GOLD, math.exp(-(d - SUN_R) / 0.012))
    else:
        rim = math.exp(-(SUN_R - d) / 0.01)
        c = mix(DISC, GOLD, rim * 0.85)

    far = ridge(u, 0.3, 0.035, 0.70)
    near = ridge(u, 2.1, 0.05, 0.80)
    if v > far:
        c = mix(FAR, c, math.exp(-(v - far) / 0.004) * 0.3)
    if v > near:
        c = NEAR
        # A faint crack in the near ground catching the light.
        crack = abs(u - 0.5 - 0.06 * math.sin(v * 31.0) - (v - near) * 0.4)
        if crack < 0.006:
            c = mix(c, FLAME, 0.55 * (1 - crack / 0.006) * (1 - (v - near) * 3))
    return c


def cif_load(path):
    """Decodes a .CIF: 16-byte header (version, signature, width, height),
    768-byte RGB palette, then LZW (9 to 12-bit codes, LSB first, clear 256,
    end 257), as src/libsys/graphics/cif.c."""
    d = open(path, "rb").read()
    w, h = struct.unpack_from("<II", d, 8)
    pal = d[16:16 + 768]
    data = d[16 + 768:]
    out = bytearray()
    pos = 0
    bits = 0
    nbits = 0

    def read(n):
        nonlocal pos, bits, nbits
        while nbits < n and pos < len(data):
            bits |= data[pos] << nbits
            pos += 1
            nbits += 8
        v = bits & ((1 << n) - 1)
        bits >>= n
        nbits -= n
        return v

    size = 9
    table = [bytes([i]) for i in range(256)] + [b"", b""]
    old = None
    while len(out) < w * h and (pos < len(data) or nbits >= size):
        code = read(size)
        if code == 257:
            break
        if code == 256:
            size = 9
            table = table[:258]
            old = None
            continue
        if old is None:
            entry = table[code]
        elif code < len(table):
            entry = table[code]
            if len(table) < 4096:
                table.append(table[old] + entry[:1])
        else:
            entry = table[old] + table[old][:1]
            if len(table) < 4096:
                table.append(entry)
        out += entry
        old = code
        if len(table) > (1 << size) - 1 and size < 12:
            size += 1
    px = bytes(out[:w * h])
    return w, h, [(pal[3 * i] / 255.0, pal[3 * i + 1] / 255.0, pal[3 * i + 2] / 255.0) for i in range(256)], px


def logo_art(path, fit):
    """An art() for the logo: centred, `fit` of the square wide, on black."""
    w0, h0, pal, full = cif_load(path)
    # Crop the black margin: the box of every pixel brighter than 0.15, plus
    # a few pixels of the glow.
    lit = [i for i, p in enumerate(full) if max(pal[p]) > 0.15]
    bx0 = max(0, min(i % w0 for i in lit) - 6)
    bx1 = min(w0, max(i % w0 for i in lit) + 7)
    by0 = max(0, min(i // w0 for i in lit) - 6)
    by1 = min(h0, max(i // w0 for i in lit) + 7)
    w, h = bx1 - bx0, by1 - by0
    px = bytes(full[(by0 + y) * w0 + bx0 + x] for y in range(h) for x in range(w))
    sw = fit
    sh = fit * h / w
    x0 = (1 - sw) / 2
    y0 = (1 - sh) / 2

    def pix(x, y):
        x = 0 if x < 0 else w - 1 if x >= w else x
        y = 0 if y < 0 else h - 1 if y >= h else y
        return pal[px[y * w + x]]

    def art_fn(u, v):
        fx = (u - x0) / sw * w - 0.5
        fy = (v - y0) / sh * h - 0.5
        if fx < -1 or fy < -1 or fx > w or fy > h:
            return (0.0, 0.0, 0.0)
        ix, iy = math.floor(fx), math.floor(fy)
        tx, ty = fx - ix, fy - iy
        a, b = pix(ix, iy), pix(ix + 1, iy)
        c, e = pix(ix, iy + 1), pix(ix + 1, iy + 1)
        return tuple((a[k] * (1 - tx) + b[k] * tx) * (1 - ty) + (c[k] * (1 - tx) + e[k] * tx) * ty
                     for k in range(3))

    return art_fn


def render(px, inset, radius, fn=None):
    """px x px RGBA. The art fills the square shrunk by `inset` on each side
    (in the art's units, so the adaptive layer can extend past the visible
    square), with corners rounded by `radius` (0 = square)."""
    rows = []
    for y in range(px):
        row = bytearray([0])
        for x in range(px):
            acc = [0.0, 0.0, 0.0]
            cover = 0
            for sy in range(SS):
                for sx in range(SS):
                    fx = (x + (sx + 0.5) / SS) / px
                    fy = (y + (sy + 0.5) / SS) / px
                    if radius > 0:
                        qx = min(fx, 1 - fx)
                        qy = min(fy, 1 - fy)
                        if qx < radius and qy < radius and math.hypot(radius - qx, radius - qy) > radius:
                            continue
                    u = -inset + fx * (1 + 2 * inset)
                    v = -inset + fy * (1 + 2 * inset)
                    col = (fn or art)(u, v)
                    for i in range(3):
                        acc[i] += col[i]
                    cover += 1
            n = SS * SS
            if cover:
                rgb = [min(255, int(round(acc[i] / cover * 255))) for i in range(3)]
            else:
                rgb = [0, 0, 0]
            row += bytes(rgb + [int(round(255 * cover / n))])
        rows.append(bytes(row))
    return rows


def write_png(path, px, rows):
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    raw = b"".join(rows)
    png = b"\x89PNG\r\n\x1a\n"
    png += chunk(b"IHDR", struct.pack(">IIBBBBB", px, px, 8, 6, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(raw, 9))
    png += chunk(b"IEND", b"")
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(png)


ADAPTIVE_XML = """<?xml version="1.0" encoding="utf-8"?>
<!-- Android 8+: the launcher masks the full-bleed art into its own shape. -->
<adaptive-icon xmlns:android="http://schemas.android.com/apk/res/android">
    <background android:drawable="@mipmap/ic_launcher_background" />
    <foreground android:drawable="@android:color/transparent" />
</adaptive-icon>
"""


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--logo", help="the game's DKELOGO.CIF; without it, the drawn icon")
    ap.add_argument("--out", default=ROOT, help="the res folder to write")
    args = ap.parse_args()
    # The legacy icon shows all of the square; a launcher may cut the
    # adaptive layer to a circle, so the logo is a little smaller there.
    legacy = logo_art(args.logo, 0.96) if args.logo else None
    layer = logo_art(args.logo, 0.90) if args.logo else None
    global SS
    if args.logo:
        SS = 2                      # bilinear already smooths the logo
    root = args.out
    for name, k in DENSITIES.items():
        d = os.path.join(root, "mipmap-" + name)
        px = int(48 * k)
        write_png(os.path.join(d, "ic_launcher.png"), px, render(px, 0.0, 0.16, legacy))
        px = int(108 * k)
        # 108 dp layer, 72 dp of it is the visible square: extend the art by
        # (108 - 72) / 2 / 72 on each side.
        write_png(os.path.join(d, "ic_launcher_background.png"), px, render(px, 0.25, 0.0, layer))
        print("mipmap-%s done" % name)
    d = os.path.join(root, "mipmap-anydpi-v26")
    os.makedirs(d, exist_ok=True)
    with open(os.path.join(d, "ic_launcher.xml"), "w") as f:
        f.write(ADAPTIVE_XML)


if __name__ == "__main__":
    main()
