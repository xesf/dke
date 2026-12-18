#!/usr/bin/env python3
"""Rebuild the side strips of a camera shot from the room's other cameras.

Usage:

    python3 tools/reproject.py SHOTS L01LC0 [--width=854] [--check] [--out=PATH]

    SHOTS   the folder `DKE_EXTSHOTS=SHOTS ./dke` wrote (one set of files
            per camera: .F.pgm .Z.pgm .pal .cam, see scene_dump_cameras)
    L01LC0  the target shot: level 01, light L, camera 0

Needs numpy (any Python with it, such as Sanitarium's .venv-outpaint).

Every other camera of the room is turned back into 3D points: its backdrop
pixels with the depth its Z picture gives them. The points are projected
into the target camera on a canvas as wide as --width, nearest point
first. The middle 640 columns are the original shot. Writes:

    <out>.ppm        the wide picture: the original in the middle, the
                     rebuilt sides, holes in magenta
    <out>.src.pgm    which camera each pixel came from (255 = original,
                     254 = hole)

--check measures each camera against the target where both see the room
(inside the original shot), to compare depth models and to find cameras
that do not match. See docs/widescreen.md.
"""
import os
import sys

import numpy as np

W0, H = 640, 480

# calculate_model_scale's table (scene.c g_zt): depth step i of 41 -> Z value.
ZT = [0xFE, 0xF9, 0xF6, 0xF2, 0xEE, 0xEB, 0xE7, 0xE3, 0xE0, 0xDC, 0xD8, 0xD4, 0xD0, 0xCC,
      0xC8, 0xC4, 0xC0, 0xBB, 0xB7, 0xB3, 0xAE, 0xA9, 0xA4, 0xA0, 0x9A, 0x95, 0x90, 0x8A,
      0x85, 0x7F, 0x78, 0x73, 0x6D, 0x66, 0x5E, 0x56, 0x4E, 0x44, 0x3B, 0x2F, 0x20]


def read_pgm(path):
    with open(path, 'rb') as f:
        data = f.read()
    parts = data.split(b'\n', 3)
    w, h = map(int, parts[1].split())
    return np.frombuffer(parts[3][:w * h], np.uint8).reshape(h, w)


class Shot:
    def __init__(self, folder, name):
        base = os.path.join(folder, name)
        self.name = name
        self.f = read_pgm(base + '.F.pgm')
        self.z = read_pgm(base + '.Z.pgm')
        with open(base + '.pal', 'rb') as fh:
            self.pal = np.frombuffer(fh.read(768), np.uint8).reshape(256, 3)
        nums = [int(v) for v in open(base + '.cam').read().split()]
        r = nums[0:9]
        # cx = (w . (R0,R3,R6)) >> 14 + T0, cy uses R1,R4,R7, cz R2,R5,R8.
        self.m = np.array([[r[0], r[3], r[6]], [r[1], r[4], r[7]], [r[2], r[5], r[8]]], np.float64) / 16384.0
        self.t = np.array(nums[9:12], np.float64)
        self.gscale, self.zfar = nums[15], nums[16]
        self.rgb = self.pal[self.f]
        self.floor = None
        self.smooth = SMOOTH

    def depth(self, model):
        """Distance along the view axis for each pixel; nan where Z is 0."""
        v = self.z.astype(np.float64)
        dmax = self.zfar * 600.0
        if model == 'table':
            # Z value -> the middle of its step, between table entries.
            tv = np.array(ZT[::-1], np.float64)                     # rising
            tt = (np.arange(41)[::-1] + 1.25) / 41.0
            t = np.interp(v, tv, tt, left=1.0, right=0.0)
        elif model == 'linear':
            t = 1.0 - v / 255.0
        else:
            raise SystemExit('unknown depth model ' + model)
        d = t * dmax
        d[self.z == 0] = np.nan
        if self.smooth:
            d = smooth_surfaces(d, self.z, self.smooth)
        if self.floor is not None:
            # Z is 0 on the floor (it hides nothing): the ray meets the
            # floor plane, world y = floor, instead.
            ys, xs = np.mgrid[0:H, 0:W0].astype(np.float64)
            K = self.gscale / 32.0
            a = (-self.t) @ self.m
            b = np.stack([(xs - 320.0) / K, (240.0 - ys) / K, -np.ones_like(xs)], -1) @ self.m
            with np.errstate(divide='ignore', invalid='ignore'):
                df = (self.floor - a[1]) / b[..., 1]
            use = (self.z == 0) & (df > 0) & (df < dmax)
            d[use] = df[use]
        return d

    def unproject(self, d):
        """World points (N x 3) of every pixel with depth d (H x W)."""
        ys, xs = np.mgrid[0:H, 0:W0].astype(np.float64)
        k = (self.gscale / 32.0) / d                                # screen = cam * k
        cam = np.stack([(xs - 320.0) / k, (240.0 - ys) / k, -d], -1)
        return (cam - self.t) @ self.m                              # m is orthonormal: inverse = transpose

    def project(self, pts, width):
        """Screen x, y and depth of world points in this camera, on a frame
        `width` wide with the shot in its middle."""
        cam = pts @ self.m.T + self.t
        d = -cam[..., 2]
        k = (self.gscale / 32.0) / np.where(d > 1, d, np.nan)
        ox = (width - W0) // 2
        return cam[..., 0] * k + 320.0 + ox, 240.0 - cam[..., 1] * k, d


SMOOTH = 6         # px radius of the depth smoothing within a surface (--smooth)


def smooth_surfaces(d, z, r):
    """Z has about 30 levels: a smooth wall comes out as flat terraces, and
    reprojected it shears at every step. Average the depth over the pixels
    within r that belong to the same surface (Z values close together), so
    the terraces become the slope they stand for. Object edges stay sharp."""
    zi = z.astype(np.int32)
    acc = np.zeros_like(d)
    cnt = np.zeros_like(d)
    valid = np.isfinite(d)
    dz = np.where(valid, d, 0.0)
    for oy in range(-r, r + 1, 2):
        for ox in range(-r, r + 1, 2):
            ys = slice(max(0, oy), H + min(0, oy)), slice(max(0, ox), W0 + min(0, ox))
            yd = slice(max(0, -oy), H + min(0, -oy)), slice(max(0, -ox), W0 + min(0, -ox))
            same = valid[ys] & valid[yd] & (np.abs(zi[ys] - zi[yd]) <= SAME_SURFACE)
            acc[yd] += np.where(same, dz[ys], 0.0)
            cnt[yd] += same
    out = np.where(cnt > 0, acc / np.maximum(cnt, 1), d)
    out[~valid] = np.nan
    return out


STRETCH = 6.0      # px of the target one source pixel may cover (--stretch)
SAME_SURFACE = 8   # Z values apart that still count as one surface


def stretch_ok(s, d, target, width, limit):
    """Source pixels that land in the target without being smeared: the
    pixel's neighbours on the same surface (the floor, or Z values close
    together) land at most `limit` px away. A surface the source sees at a
    grazing angle spreads over many target pixels and streaks: left out.
    Where the neighbour is another surface (an object's edge), the gap is
    what the source cannot see, not a stretch."""
    ys, xs = np.mgrid[0:H, 0:W0].astype(np.float64)
    k = (s.gscale / 32.0) / d
    cam = np.stack([(xs - 320.0) / k, (240.0 - ys) / k, -d], -1)
    X, Y, _ = target.project((cam - s.t) @ s.m, width)
    z = s.z.astype(np.int32)
    floor = z == 0
    worst = np.zeros((H, W0))
    for dy, dx in ((0, 1), (1, 0)):
        a = (slice(0, H - dy), slice(0, W0 - dx))
        b = (slice(dy, H), slice(dx, W0))
        same = (floor[a] & floor[b]) | (~floor[a] & ~floor[b] & (np.abs(z[a] - z[b]) <= SAME_SURFACE))
        dist = np.hypot(X[b] - X[a], Y[b] - Y[a])
        dist = np.where(same & np.isfinite(dist), dist, 0.0)
        worst[a] = np.maximum(worst[a], dist)
        worst[b] = np.maximum(worst[b], dist)
    return worst <= limit


def splat(target, sources, width, model, sub=3, limit=None):
    """Every source camera's points into the target, nearest first.
    Returns colour (H x width x 3), depth, the source index per pixel and
    whether the point is floor (Z 0 in its source: it hides nothing)."""
    col = np.zeros((H, width, 3), np.uint8)
    flo = np.zeros((H, width), bool)
    dep = np.full((H, width), np.inf)
    src = np.full((H, width), 254, np.uint8)
    for si, s in enumerate(sources):
        d = s.depth(model)
        keep = stretch_ok(s, d, target, width, limit) if limit else np.ones((H, W0), bool)
        for oy in range(sub):
            for ox in range(sub):
                # Sub-pixel samples, so a magnified source leaves no gaps.
                fy, fx = (oy + 0.5) / sub - 0.5, (ox + 0.5) / sub - 0.5
                ys, xs = np.mgrid[0:H, 0:W0].astype(np.float64)
                k = (s.gscale / 32.0) / d
                cam = np.stack([(xs + fx - 320.0) / k, (240.0 - ys - fy) / k, -d], -1)
                pts = (cam - s.t) @ s.m
                X, Y, D = target.project(pts, width)
                ok = np.isfinite(X) & np.isfinite(D) & keep
                X, Y = np.floor(X + 0.5), np.floor(Y + 0.5)
                ok &= (X >= 0) & (X < width) & (Y >= 0) & (Y < H)
                xi, yi, di = X[ok].astype(int), Y[ok].astype(int), D[ok]
                ci = s.rgb[ok]
                fi = (s.z == 0)[ok]
                order = np.argsort(-di)                             # far first, near last wins
                xi, yi, di, ci, fi = xi[order], yi[order], di[order], ci[order], fi[order]
                nearer = di < dep[yi, xi]
                xi, yi, di, ci, fi = xi[nearer], yi[nearer], di[nearer], ci[nearer], fi[nearer]
                dep[yi, xi] = di
                col[yi, xi] = ci
                src[yi, xi] = si
                flo[yi, xi] = fi
    return col, dep, src, flo


def write_ppm(path, img):
    with open(path, 'wb') as f:
        f.write(b'P6\n%d %d\n255\n' % (img.shape[1], img.shape[0]))
        f.write(np.ascontiguousarray(img).tobytes())


def write_pgm(path, img):
    with open(path, 'wb') as f:
        f.write(b'P5\n%d %d\n255\n' % (img.shape[1], img.shape[0]))
        f.write(np.ascontiguousarray(img).tobytes())


def main(argv):
    args = [a for a in argv if not a.startswith('--')]
    opts = dict(a[2:].split('=', 1) if '=' in a else (a[2:], '1') for a in argv if a.startswith('--'))
    if len(args) != 2:
        print(__doc__)
        return 2
    folder, name = args
    width = int(opts.get('width', 854))
    model = opts.get('depth', 'table')
    prefix = name[:name.index('C') + 1]
    names = sorted(n[:-4] for n in os.listdir(folder) if n.startswith(prefix) and n.endswith('.cam'))
    target = Shot(folder, name)
    others = [Shot(folder, n) for n in names if n != name]
    for s in [target] + others:
        if 'floor' in opts:
            s.floor = float(opts['floor'])
        s.smooth = int(opts.get('smooth', SMOOTH))
    if 'only' in opts:
        others = [s for s in others if s.name in opts['only'].split(',')]
    ox = (width - W0) // 2
    limit = float(opts.get('stretch', STRETCH))   # 0: no stretch test

    if 'check' in opts:
        tz = target.z
        for s in others:
            for m in ('table', 'linear'):
                col, dep, src, _ = splat(target, [s], width, m)
                mid = col[:, ox:ox + W0].astype(np.int32)
                hit = (src[:, ox:ox + W0] != 254) & (tz != 0)
                if not hit.any():
                    print('%s %-6s no overlap' % (s.name, m))
                    continue
                err = np.abs(mid - target.rgb.astype(np.int32)).sum(-1)[hit]
                fl = (src[:, ox:ox + W0] != 254) & (tz == 0)
                ferr = np.abs(mid - target.rgb.astype(np.int32)).sum(-1)[fl]
                print('%s %-6s overlap %6d px  mean err %5.1f  median %3d  floor %6d px err %5.1f  sides %6d px' % (
                    s.name, m, hit.sum(), err.mean(), np.median(err), fl.sum(), ferr.mean() if fl.any() else 0,
                    ((src[:, :ox] != 254).sum() + (src[:, ox + W0:] != 254).sum())))
        return 0

    # Each camera on its own: how well it matches the target where both see
    # the room, then its layer with pinholes closed. The sides are filled
    # from the best camera first; a camera that cannot be checked (too
    # little overlap) or matches badly is left out unless --all.
    layers = []
    tz = target.z
    for s in others:
        col, dep, src, flo = splat(target, [s], width, model, limit=limit)
        mid = col[:, ox:ox + W0].astype(np.int32)
        hit = src[:, ox:ox + W0] != 254
        n = int(hit.sum())
        err = float(np.abs(mid - target.rgb.astype(np.int32)).sum(-1)[hit].mean()) if n else 999.0
        ok = n >= MIN_OVERLAP and err <= MAX_ERR
        print('  %s: overlap %6d px, mean err %5.1f%s' % (s.name, n, err, '' if ok else '  (left out)'))
        if ok or 'all' in opts:
            have = src != 254
            zv = zvalue(target, dep, flo)
            close_pinholes(col, zv, have)
            layers.append((err, s.name, col, have, zv))
    layers.sort(key=lambda l: l[0])

    out = np.zeros((H, width, 3), np.uint8)
    zout = np.zeros((H, width), np.uint8)
    srcmap = np.full((H, width), 254, np.uint8)
    for k, (err, nm, col, have, zv) in enumerate(layers):
        put = have & (srcmap == 254)
        out[put] = col[put]
        zout[put] = zv[put]
        srcmap[put] = k
    sparse = (srcmap != 254) & (density(srcmap != 254, SPARSE_R) < SPARSE_MIN)
    sparse[:, ox:ox + W0] = False
    srcmap[sparse] = 254                                  # scattered bits guide nothing: holes
    holes = srcmap == 254
    if 'holes' not in opts:
        fill_holes(out, zout, ~holes)                     # what no camera sees, from around it
    else:
        out[holes] = (255, 0, 255)
    out[:, ox:ox + W0] = target.rgb
    zout[:, ox:ox + W0] = target.z
    srcmap[:, ox:ox + W0] = 255
    path = opts.get('out', os.path.join(folder, name + '.wide'))
    write_ppm(path + '.ppm', out)
    write_pgm(path + '.z.pgm', zout)
    write_pgm(path + '.src.pgm', srcmap)
    side = np.concatenate([srcmap[:, :ox], srcmap[:, ox + W0:]], 1)
    print('%s: sides %d px, rebuilt %d (%.0f%%), from %s' % (
        name, side.size, (side != 254).sum(), 100.0 * (side != 254).mean(),
        ', '.join('%s %d' % (layers[k][1], (side == k).sum()) for k in range(len(layers)))))
    return 0


SPARSE_R = 4           # a rebuilt pixel keeps when at least SPARSE_MIN of the
SPARSE_MIN = 0.5       # (2R+1)^2 pixels around it are rebuilt too


def density(mask, r):
    """Share of set pixels in the (2r+1)^2 window around each pixel."""
    c = np.pad(mask.astype(np.int32), ((r + 1, r), (r + 1, r))).cumsum(0).cumsum(1)
    n = 2 * r + 1
    tot = c[n:, n:] - c[:-n, n:] - c[n:, :-n] + c[:-n, :-n]
    return tot / float(n * n)


MIN_OVERLAP = 5000      # px of the target a camera must also see to be checked
MAX_ERR = 40.0          # its mean colour error there (sum of |dR|+|dG|+|dB|)


def zvalue(target, dep, flo):
    """Depth along the target's view axis -> its Z picture's scale (the
    inverse of Shot.depth's 'table' model); 0 on the floor and where no
    point landed."""
    tv = np.array(ZT[::-1], np.float64)
    tt = (np.arange(41)[::-1] + 1.25) / 41.0
    t = dep / (target.zfar * 600.0)
    v = np.interp(t, tt[::-1], tv[::-1])              # tt falling -> rising
    v[~np.isfinite(dep) | flo | (t >= 1.0)] = 0
    return np.clip(np.round(v), 0, 254).astype(np.uint8)


def fill_holes(col, zv, have):
    """Grow the rebuilt picture into the holes no camera sees, a ring at a
    time, each new pixel the mean of its filled neighbours (Z: their
    nearest, so a hole hides at most what is around it)."""
    while not have.all():
        before = have.sum()
        close_pinholes(col, zv, have, rounds=1, need=1)
        if have.sum() == before:
            break


def close_pinholes(col, zv, have, rounds=2, need=5):
    """Fill holes with at least `need` of their 8 neighbours filled, from
    their mean: the gaps a magnified source leaves between its points."""
    for _ in range(rounds):
        h = have.astype(np.int32)
        p = np.pad(h, 1)
        c = np.pad(col.astype(np.int32) * h[..., None], ((1, 1), (1, 1), (0, 0)))
        cnt = np.zeros_like(h)
        acc = np.zeros(col.shape, np.int32)
        zp = np.pad(zv.astype(np.int32) * h, 1)
        zmax = np.zeros_like(h)
        for dy in (-1, 0, 1):
            for dx in (-1, 0, 1):
                if dy == 0 and dx == 0:
                    continue
                sl = (slice(1 + dy, 1 + dy + h.shape[0]), slice(1 + dx, 1 + dx + h.shape[1]))
                cnt += p[sl]
                acc += c[sl]
                zmax = np.maximum(zmax, zp[sl])
        fill = (~have) & (cnt >= need)
        col[fill] = (acc[fill] // cnt[fill][:, None]).astype(np.uint8)
        zv[fill] = zmax[fill]
        have |= fill


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
