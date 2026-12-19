#!/usr/bin/env python3
"""Fill what no camera sees in a reprojected wide shot.

Usage (with a Python that has torch, diffusers and huggingface_hub, such as
Sanitarium's .venv-outpaint):

    python tools/inpaint.py SHOTS L01LC1 [--strength=S] [--seed=N | --seeds=N,N,..] [--prompt=TEXT]

Reads SHOTS/<name>.wide.ppm and SHOTS/<name>.wide.src.pgm from
tools/reproject.py (254 in the .src.pgm marks a hole) and rewrites the
.wide.ppm with the holes filled. The original 640 columns and the
reprojected pixels are kept as they are: they guide the fill.

1. LaMa fills the holes at 1x (the shapes: lines and edges carried on).
2. With --strength above 0, the SDXL inpainting model redraws the holes at
   2x from LaMa's fill (img2img strength S), for texture: LaMa alone gives
   smooth patches. The mask covers only the holes.
3. Each side's new pixels take the colours of the known pixels on that
   side, then the fine detail of the original next to the join: sharpened
   or softened, and grain (tools/reproject.py's restore_detail).

The depth of the holes is left as tools/reproject.py grew it from around
them. With --seeds, nothing is rewritten: each seed's result goes to
<name>.wide.s<seed>.ppm and all their bands to <name>.wide.seeds.png, to
choose from. See docs/widescreen.md.
"""
import os
import sys

import numpy as np
from PIL import Image

W0 = 640
LAMA = ("fashn-ai/LaMa", "big-lama.pt")
SDXL = "diffusers/stable-diffusion-xl-1.0-inpainting-0.1"
PROMPT = ("dark fantasy interior, rough plastered stone walls, rusty iron and brass fittings, "
          "warm torchlight, pre-rendered 1990s 3D game background, detailed texture")
NEGATIVE = "people, text, watermark, frame, border, blurry, smooth, cartoon"


def read_pnm(path):
    data = open(path, "rb").read()
    parts = data.split(b"\n", 3)
    w, h = map(int, parts[1].split())
    ch = 3 if parts[0] == b"P6" else 1
    a = np.frombuffer(parts[3][:w * h * ch], np.uint8)
    return a.reshape(h, w, 3) if ch == 3 else a.reshape(h, w)


def write_ppm(path, img):
    with open(path, "wb") as f:
        f.write(b"P6\n%d %d\n255\n" % (img.shape[1], img.shape[0]))
        f.write(np.ascontiguousarray(img).tobytes())


def dilate(mask, r):
    out = mask.copy()
    for dy in range(-r, r + 1):
        for dx in range(-r, r + 1):
            out |= np.roll(np.roll(mask, dy, 0), dx, 1)
    return out


def box(a, r):
    """Mean over the (2r+1)^2 window (edges clamped), per channel."""
    p = np.pad(a, ((r + 1, r), (r + 1, r)) + ((0, 0),) * (a.ndim - 2), mode="edge").astype(np.float64)
    c = p.cumsum(0).cumsum(1)
    n = 2 * r + 1
    return (c[n:, n:] - c[:-n, n:] - c[n:, :-n] + c[:-n, :-n]) / (n * n)


def lama_fill(img, mask):
    import torch
    import torch.jit._serialization as script
    from huggingface_hub import hf_hub_download
    model = script.load(hf_hub_download(*LAMA), map_location="cpu").eval()
    h, w = mask.shape
    hp, wp = (h + 7) // 8 * 8, (w + 7) // 8 * 8
    x = np.zeros((hp, wp, 3), np.float32)
    x[:h, :w] = img / 255.0
    m = np.zeros((hp, wp), np.float32)
    m[:h, :w] = mask
    t = torch.from_numpy(x).permute(2, 0, 1)[None]
    tm = torch.from_numpy(m)[None, None]
    with torch.no_grad():
        out = model(t * (1 - tm), tm)[0].permute(1, 2, 0).clamp(0, 1).numpy()
    out = (out[:h, :w] * 255 + 0.5).astype(np.uint8)
    return np.where(mask[..., None], out, img)


_PIPE = {}
PAD = 48                      # pixels mirrored out past each edge for SDXL


def sdxl_redraw(img, mask, strength, seed, prompt, steps=40, guidance=6.0):
    import torch
    from diffusers import AutoPipelineForInpainting
    device = "mps" if torch.backends.mps.is_available() else ("cuda" if torch.cuda.is_available() else "cpu")
    dtype = torch.float32 if device == "cpu" else torch.float16
    pipe = _PIPE.get(device)
    if pipe is None:            # loaded once for all the seeds of a run
        pipe = AutoPipelineForInpainting.from_pretrained(SDXL, torch_dtype=dtype, variant="fp16").to(device)
        pipe.set_progress_bar_config(disable=True)
        _PIPE[device] = pipe
    h, w = mask.shape
    # SDXL draws pale blocks along the edges of its canvas: the picture is
    # mirrored out by PAD pixels all round, drawn too, and cut off again.
    P = PAD
    big = np.pad(img, ((P, P), (P, P), (0, 0)), mode="reflect")
    bmask = np.pad(mask, P, mode="reflect")
    bmask[:, :P] |= bmask[:, P:P + 1]
    bmask[:, -P:] |= bmask[:, -P - 1:-P]
    bmask[:P] |= bmask[P:P + 1]
    bmask[-P:] |= bmask[-P - 1:-P]
    bh, bw = h + 2 * P, w + 2 * P
    W2, H2 = (bw * 2 + 7) // 8 * 8, (bh * 2 + 7) // 8 * 8
    canvas = Image.fromarray(big).resize((W2, H2), Image.LANCZOS)
    m2 = Image.fromarray((dilate(bmask, 2) * 255).astype(np.uint8)).resize((W2, H2), Image.NEAREST)
    g = torch.Generator(device="cpu").manual_seed(seed)
    out = pipe(prompt=prompt, negative_prompt=NEGATIVE, image=canvas, mask_image=m2, width=W2, height=H2,
               strength=strength, num_inference_steps=steps, guidance_scale=guidance, generator=g).images[0]
    small = np.asarray(out.resize((bw, bh), Image.LANCZOS))[P:P + h, P:P + w]
    return np.where(mask[..., None], small, img)


BIG_R, BIG_SHARE = 10, 0.7    # a hole pixel is in a large hole when 70% of the 21x21 around it is hole


def match_colour(fill, img, holes, ox, reach=48):
    """Each side's new pixels take the mean and spread of each channel of
    the known pixels on that side (the reprojected parts and the original's
    first `reach` columns): the model draws in its own colours."""
    out = fill.astype(np.float64)
    h, w = holes.shape
    for x0, x1, k0, k1 in ((0, ox, 0, ox + reach), (ox + W0, w, ox + W0 - reach, w)):
        region = np.zeros_like(holes)
        region[:, x0:x1] = True
        new = holes & region
        known = np.zeros_like(holes)
        known[:, k0:k1] = True
        known &= ~holes
        if new.sum() < 50 or known.sum() < 50:
            continue
        for c in range(3):
            a, b = out[..., c][new], img[..., c][known].astype(np.float64)
            sa = a.std() or 1.0
            out[..., c][new] = (a - a.mean()) * (b.std() / sa) + b.mean()
    return np.clip(out + 0.5, 0, 255).astype(np.uint8)


def finish(img, lama, holes, ox, name, strength, seed, prompt):
    """Steps 2 and 3 for one seed: the wide shot with its holes filled."""
    fill, redrawn = lama, 0
    h, w = holes.shape
    if strength > 0:
        # Only large holes: the small gaps between reprojected parts keep
        # LaMa's fill, which follows the parts around them.
        big = holes & (box(holes[..., None].astype(float), BIG_R)[..., 0] > BIG_SHARE)
        big = dilate(big, 3) & holes
        redrawn = int(big.sum())
        if big.any():
            fill = sdxl_redraw(fill, big, strength, seed, prompt)
        fill = match_colour(fill, img, holes, ox)
    else:
        fill = fill.copy()
    # The new pixels take the fine detail of the original next to each join
    # (tools/reproject.py's restore_detail): SDXL at 2x, scaled down, is soft.
    import types
    import reproject
    orig = types.SimpleNamespace(rgb=img[:, ox:ox + W0])
    reproject.restore_detail(fill, holes, orig, ox, name, seed, what='fill')
    out = np.where(holes[..., None], fill, img)
    reproject.seam_blend(out, ox)                  # no line where the band meets the original
    out[:, ox:ox + W0] = img[:, ox:ox + W0]
    return out, redrawn


def main(argv):
    args = [a for a in argv if not a.startswith("--")]
    opts = dict(a[2:].split("=", 1) if "=" in a else (a[2:], "1") for a in argv if a.startswith("--"))
    if len(args) != 2:
        print(__doc__)
        return 2
    shots, name = args
    base = os.path.join(shots, name + ".wide")
    img = read_pnm(base + ".ppm").copy()
    src = read_pnm(base + ".src.pgm")
    h, w = src.shape
    ox = (w - W0) // 2
    holes = src == 254
    holes[:, ox:ox + W0] = False
    if not holes.any():
        print("%s: no holes" % name)
        return 0
    lama = lama_fill(img, holes)
    strength = float(opts.get("strength", 0))
    prompt = opts.get("prompt", PROMPT)
    seeds = [int(x) for x in opts.get("seeds", opts.get("seed", "1")).split(",")]
    sheet = []
    for seed in seeds:
        out, redrawn = finish(img, lama, holes, ox, name, strength, seed, prompt)
        if "seeds" not in opts:
            write_ppm(base + ".ppm", out)
        else:
            write_ppm("%s.s%d.ppm" % (base, seed), out)
        if len(seeds) > 1:
            sheet.append(np.concatenate([out[:, :ox + 40], np.zeros((h, 4, 3), np.uint8),
                                         out[:, ox + W0 - 40:]], 1))
        print("%s seed %d: %d px filled by LaMa, %d of them redrawn by SDXL (strength %.2f)"
              % (name, seed, holes.sum(), redrawn, strength))
    if sheet:
        # The bands of every seed side by side, each with 40 original columns
        # at its join: pick one, then run again with --seed=N.
        gap = np.full((h, 8, 3), 255, np.uint8)
        Image.fromarray(np.concatenate(sum(([s, gap] for s in sheet), [])[:-1], 1)).save(base + ".seeds.png")
        print("wrote %s.s<seed>.ppm and %s.seeds.png; seeds left to right: %s"
              % (base, base, ",".join(map(str, seeds))))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
