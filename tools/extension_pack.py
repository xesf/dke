#!/usr/bin/env python3
"""Build or list the wide view's extension pack (docs/widescreen.md).

The pack holds only new pixels: for each camera shot, the strip left and
the strip right of the original 640 x 480 picture, in the shot's own
palette, and their depth on the Z picture's scale. Never the original's
pixels.

    tools/extension_pack.py build PACK SHOTS NAME[=RECORD] ...
        SHOTS/NAME.wide.ppm   854 x 480, from tools/reproject.py
        SHOTS/NAME.wide.z.pgm its depth
        SHOTS/NAME.pal        the shot's palette (DKE_EXTSHOTS)
        RECORD                how the strips were made (kept in the pack)
    tools/extension_pack.py list PACK

NAME is the shot as DKE_EXTSHOTS names it: L<level><light>C<camera>, as in
L01LC0. Put the pack at bin/game/extension.pak, or point DKE_EXTENSION at
it.

Format (little-endian; read by src/extension.c):

    "DKEX" u32 version (1) u32 count
    count x { char name[12]; u16 strip_w; u16 height; u32 offset }
    at offset: left F, right F, left Z, right Z (strip_w x height bytes
    each, rows top to bottom)
    then "NOTE" u32 size, the record (UTF-8 text, one line a shot)

Python 3, standard library only.
"""
import struct
import sys

MAGIC = b"DKEX"
VERSION = 1
BASE_W, WIDE_W, H = 640, 854, 480
STRIP = (WIDE_W - BASE_W) // 2
ENTRY = 20


def read_pnm(path):
    data = open(path, "rb").read()
    fields, pos = [], 0
    while len(fields) < 4:
        while data[pos:pos + 1].isspace():
            pos += 1
        end = pos
        while not data[end:end + 1].isspace():
            end += 1
        fields.append(data[pos:end])
        pos = end
    w, h = int(fields[1]), int(fields[2])
    return fields[0], w, h, data[pos + 1:]


def nearest_index(pal):
    cache = {}

    def find(r, g, b):
        key = (r << 16) | (g << 8) | b
        hit = cache.get(key)
        if hit is None:
            best, hit = 1 << 30, 0
            for i in range(256):
                pr, pg, pb = pal[3 * i], pal[3 * i + 1], pal[3 * i + 2]
                d = (pr - r) * (pr - r) * 3 + (pg - g) * (pg - g) * 4 + (pb - b) * (pb - b) * 2
                if d < best:
                    best, hit = d, i
            cache[key] = hit
        return hit
    return find


def strips(shots, name):
    kind, w, h, rgb = read_pnm("%s/%s.wide.ppm" % (shots, name))
    zkind, zw, zh, z = read_pnm("%s/%s.wide.z.pgm" % (shots, name))
    if kind != b"P6" or zkind != b"P5" or (w, h) != (WIDE_W, H) or (zw, zh) != (WIDE_W, H):
        raise SystemExit("%s: need %d x %d P6 and P5 pictures" % (name, WIDE_W, H))
    pal = open("%s/%s.pal" % (shots, name), "rb").read(768)
    find = nearest_index(pal)
    out = []
    for x0 in (0, STRIP + BASE_W):                     # F, left then right
        b = bytearray()
        for y in range(H):
            for x in range(x0, x0 + STRIP):
                p = 3 * (y * WIDE_W + x)
                b.append(find(rgb[p], rgb[p + 1], rgb[p + 2]))
        out.append(bytes(b))
    for x0 in (0, STRIP + BASE_W):                     # Z
        out.append(b"".join(z[y * WIDE_W + x0:y * WIDE_W + x0 + STRIP] for y in range(H)))
    return out


def build(pack, shots, specs):
    items = []
    for spec in specs:
        name, _, record = spec.partition("=")
        if len(name) > 11:
            raise SystemExit("%s: a name has at most 11 characters" % name)
        items.append((name, record, strips(shots, name)))
        print("%s: %d x %d strips" % (name, STRIP, H))
    head = struct.pack("<4sII", MAGIC, VERSION, len(items))
    off = len(head) + ENTRY * len(items)
    table, body = b"", b""
    for name, record, parts in items:
        table += struct.pack("<12sHHI", name.encode(), STRIP, H, off + len(body))
        body += b"".join(parts)
    note = "".join("%s: %s\n" % (n, r or "-") for n, r, _ in items).encode()
    with open(pack, "wb") as f:
        f.write(head + table + body + b"NOTE" + struct.pack("<I", len(note)) + note)
    print("%s: %d shots" % (pack, len(items)))


def list_pack(pack):
    data = open(pack, "rb").read()
    magic, version, count = struct.unpack_from("<4sII", data, 0)
    if magic != MAGIC:
        raise SystemExit("%s: not an extension pack" % pack)
    print("%s: version %d, %d shots" % (pack, version, count))
    end = 12
    for i in range(count):
        name, sw, h, off = struct.unpack_from("<12sHHI", data, 12 + ENTRY * i)
        print("  %-11s %d x %d at %d" % (name.rstrip(b"\0").decode(), sw, h, off))
        end = max(end, off + 4 * sw * h)
    if data[end:end + 4] == b"NOTE":
        n = struct.unpack_from("<I", data, end + 4)[0]
        print(data[end + 8:end + 8 + n].decode(), end="")


def main(argv):
    if len(argv) >= 4 and argv[0] == "build":
        build(argv[1], argv[2], argv[3:])
    elif len(argv) == 2 and argv[0] == "list":
        list_pack(argv[1])
    else:
        print(__doc__)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
