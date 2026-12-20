#!/usr/bin/env python3
"""Make extension art for many rooms at low priority, a shot at a time.

    python tools/extension_batch.py capture GAME SHOTS [ROOM ...]
    python tools/extension_batch.py run SHOTS [ROOM|SHOT ...] [--seeds=1,2,3] [--until=HH:MM] [--fast]
    python tools/extension_batch.py review SHOTS [ROOM|SHOT ...]
    python tools/extension_batch.py pick SHOTS RECIPES [PICKS]

    GAME   the game folder (bin/game): ./dke there saves the cameras
    SHOTS  the folder the cameras go to and the art is made in
    ROOM   a level and light as the shots are named: L10L (day), L10N
           (night). Default: every room in GAME/datas, or every room
           saved in SHOTS.
    SHOT   one shot, such as L10LC3

capture  runs ./dke once per room (DKE_GOTO, DKE_NIGHT, DKE_EXTSHOTS)
         and saves every camera of it. Rooms already saved are skipped.
run      for each shot not done yet: the room's floor height (found once
         per room, tools/reproject.py --findfloor), reprojection, then
         inpainting with each seed. Shots that other cameras rebuild 90%
         of get one seed. Shots they rebuild less than 10% of are
         invented: they are drawn at full strength from their own
         prompts in tools/extension_prompts.txt, and skipped until they
         have them. The rest use the shared prompt at strength 0.6. CLIP (openai/clip-vit-large-patch14) puts the
         seeds in order: how much each band's 107 x 120 tiles look like
         some part of the original picture. That order is a first sort,
         not a judgement. Writes per shot
             SHOTS/NAME.wide.s<seed>.ppm    each seed's wide picture
             SHOTS/review/NAME.png          the bands of every seed, the
                                            first-sorted on the left
             SHOTS/NAME.batch.json          options, seeds in order
         Stop it any time (Ctrl-C): the shot under way is done again
         next run. --until stops before starting a shot after HH:MM.
review   writes SHOTS/review/index.html: each done shot's seeds whole, to
         click the best one (or "none"); the page lists the picks as
         "NAME SEED" lines to save as a PICKS file.
pick     adds a recipe line for each done shot that RECIPES does not have
         yet, with the first-sorted seed. With PICKS, only the shots in it,
         with the picked seed; "none" leaves the shot out. Look at SHOTS/review and change
         the seeds you disagree with; then tools/extension_build.py.

run is gentle unless --fast: on macOS it runs as a background task
(taskpolicy -b: efficiency cores, low disk priority), elsewhere at nice
19, and numpy and torch use at most 2 CPU threads. SDXL still uses the
GPU. See docs/widescreen.md.
"""
import json
import os
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
THREADS = "2"
SEEDS = "1,2,3"
STRENGTH = "0.6"              # shots other cameras rebuild part of: the shared prompt
INVENTED_SHARE = 0.1          # rebuilt share below which a shot's bands are invented:
INVENTED_STRENGTH = "1.0"     # full strength, with the shot's own prompts
ONE_SEED_SHARE = 0.9          # rebuilt share of the bands above which one seed does
TILE = 120
CLIP = "openai/clip-vit-large-patch14"


def gentle(argv):
    """Run again as a low-priority process with few threads, once."""
    if os.environ.get("DKE_BATCH_GENTLE") or "--fast" in argv:
        return
    env = dict(os.environ, DKE_BATCH_GENTLE="1", OMP_NUM_THREADS=THREADS, VECLIB_MAXIMUM_THREADS=THREADS,
               MKL_NUM_THREADS=THREADS, OPENBLAS_NUM_THREADS=THREADS, PYTORCH_ENABLE_MPS_FALLBACK="1")
    cmd = [sys.executable, os.path.abspath(__file__)] + argv
    if sys.platform == "darwin" and shutil.which("taskpolicy"):
        cmd = ["taskpolicy", "-b"] + cmd
    elif shutil.which("nice"):
        cmd = ["nice", "-n", "19"] + cmd
    os.execvpe(cmd[0], cmd, env)


# ---------------------------------------------------------------- capture

def game_rooms(game):
    """Rooms (L10L, L10N, ...) with their camera count, from the pictures."""
    rooms = {}
    datas = os.path.join(game, "datas")
    for d in sorted(os.listdir(datas)):
        img = os.path.join(datas, d, "IMAGES")
        if not (d.lower().startswith("l") and d[1:].isdigit() and os.path.isdir(img)):
            continue
        for f in os.listdir(img):
            u = f.upper()
            # F<light><level>C<camera>L0.CIF: the room's first state only.
            if u.startswith("F") and u.endswith("L0.CIF") and "C" in u:
                light, level = u[1], u[2:u.index("C")]
                if level.isdigit():
                    key = "L%02d%s" % (int(level), light)
                    rooms[key] = rooms.get(key, 0) + 1
    return rooms


def saved(shots, room):
    return sorted(f[:-4] for f in os.listdir(shots) if f.startswith(room + "C") and f.endswith(".cam"))


def capture(game, shots, only):
    os.makedirs(shots, exist_ok=True)
    rooms = game_rooms(game)
    cfg = os.path.join(game, "DKEGAME.CFG")
    keep = open(cfg, "rb").read() if os.path.exists(cfg) else None
    bad = []
    try:
        for room, n in sorted(rooms.items()):
            if only and room not in only:
                continue
            have = len(saved(shots, room))
            if have >= n:
                continue
            env = dict(os.environ, DKE_NEWGAME="1", DKE_GOTO=str(int(room[1:3])), DKE_EXTSHOTS=os.path.abspath(shots),
                       DKE_FRAMES="150", DKE_NOAUDIO="1", DKE_NOMOVIE="1")
            env.pop("DKE_NIGHT", None)
            if room[3] == "N":
                env["DKE_NIGHT"] = "1"
            try:
                subprocess.run(["./dke"], cwd=game, env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                               timeout=180)
            except subprocess.TimeoutExpired:
                pass
            have = len(saved(shots, room))
            print("%s: %d of %d cameras" % (room, have, n), flush=True)
            if have < n:
                bad.append(room)
    finally:
        if keep is not None:
            open(cfg, "wb").write(keep)         # runs rewrite the game's settings
    if bad:
        print("not saved in full: %s" % " ".join(bad))
    return 1 if bad else 0


# ---------------------------------------------------------------- run

class Clip:
    """How much each band tile looks like some tile of the original."""

    def __init__(self):
        import torch
        from transformers import CLIPModel, CLIPProcessor
        torch.set_num_threads(int(THREADS))
        self.torch = torch
        self.model = CLIPModel.from_pretrained(CLIP).eval()
        self.proc = CLIPProcessor.from_pretrained(CLIP)

    def embed(self, tiles):
        from PIL import Image
        with self.torch.no_grad():
            x = self.proc(images=[Image.fromarray(t) for t in tiles], return_tensors="pt")
            e = self.model.get_image_features(**x)
            if not self.torch.is_tensor(e):
                e = e.pooler_output
        return self.torch.nn.functional.normalize(e, dim=-1).numpy()

    def score(self, img, holes, ox, w0):
        import numpy as np
        h, w = holes.shape
        ref = [img[y:y + TILE, x:x + ox] for y in range(0, h, TILE) for x in range(ox, ox + w0 - ox + 1, ox)]
        band, weight = [], []
        for x in (0, ox + w0):
            for y in range(0, h, TILE):
                band.append(img[y:y + TILE, x:x + ox])
                weight.append(holes[y:y + TILE, x:x + ox].mean() + 1e-3)
        sim = (self.embed(band) @ self.embed(ref).T).max(1)
        weight = np.array(weight)
        return float((sim * weight).sum() / weight.sum())


def shot_list(shots, only):
    names = sorted(f[:-4] for f in os.listdir(shots) if f.endswith(".cam"))
    if only:
        names = [n for n in names if n in only or n[:n.index("C")] in only]
    return names


def room_floor(shots, room):
    import reproject
    path = os.path.join(shots, room + ".floor")
    if os.path.exists(path):
        t = open(path).read().strip()
        return None if t == "none" else int(t)
    best = reproject.find_floor([s for s in (reproject.Shot(shots, n) for n in saved(shots, room)) if s.has_z])
    y = None if best is None else int(round(best[0]))
    open(path, "w").write("none\n" if y is None else "%d\n" % y)
    print("%s: floor %s" % (room, "not found" if y is None else y), flush=True)
    return y


def sheet(shots, name, order):
    import numpy as np
    from PIL import Image
    import inpaint
    parts = []
    for s in order:
        a = inpaint.read_pnm(os.path.join(shots, "%s.wide.s%d.ppm" % (name, s)))
        h, w = a.shape[:2]
        ox = (w - inpaint.W0) // 2
        parts += [a[:, :ox + 40], np.zeros((h, 4, 3), np.uint8), a[:, ox + inpaint.W0 - 40:],
                  np.full((h, 8, 3), 255, np.uint8)]
    os.makedirs(os.path.join(shots, "review"), exist_ok=True)
    Image.fromarray(np.concatenate(parts[:-1], 1)).save(os.path.join(shots, "review", name + ".png"))


def run(shots, only, opts):
    import numpy as np
    sys.path.insert(0, HERE)
    import inpaint
    import reproject
    seeds_all = [int(s) for s in opts.get("seeds", SEEDS).split(",")]
    deadline = None
    if "until" in opts:
        # The next time it is HH:MM, today or tomorrow.
        hh, mm = map(int, opts["until"].split(":"))
        now = time.localtime()
        deadline = time.mktime(now[:3] + (hh, mm, 0) + now[6:])
        if deadline <= time.time():
            deadline += 24 * 3600
    clip = None
    names = shot_list(shots, only)
    todo = [n for n in names if not os.path.exists(os.path.join(shots, n + ".batch.json"))]
    print("%d shots, %d to do" % (len(names), len(todo)), flush=True)
    for k, name in enumerate(todo):
        if deadline and time.time() >= deadline:
            print("stopped: it is past %s; run again to go on" % opts["until"])
            return 0
        t0 = time.time()
        room = name[:name.index("C")]
        y = room_floor(shots, room)
        rep = ["--floor=%d" % y] if y is not None else []
        reproject.main([shots, name] + rep)
        base = os.path.join(shots, name + ".wide")
        src = inpaint.read_pnm(base + ".src.pgm")
        h, w = src.shape
        ox = (w - inpaint.W0) // 2
        holes = src == 254
        holes[:, ox:ox + inpaint.W0] = False
        bands = np.ones_like(holes)
        bands[:, ox:ox + inpaint.W0] = False
        share = 1.0 - holes.sum() / bands.sum()
        seeds = seeds_all[:1] if share >= ONE_SEED_SHARE else seeds_all
        if share < INVENTED_SHARE:
            # Bands mostly invented: SDXL draws them from the shot's own
            # words (tools/extension_prompts.txt) at full strength. At
            # lower strength it keeps LaMa's smear and gives every room
            # the same wall. No words yet: left for later.
            if not inpaint.side_prompts(name):
                print("%s: rebuilt %d%%, needs its prompts in %s; skipped"
                      % (name, share * 100, os.path.basename(inpaint.PROMPTS)), flush=True)
                continue
            opt = ["--strength=" + INVENTED_STRENGTH]
        else:
            # Mixed: full strength fills the gaps between rebuilt parts in
            # patches of its own colours; the shared prompt at 0.6 follows them.
            opt = ["--strength=" + STRENGTH, "--shared-prompt"]
        inp = opt + ["--seeds=" + ",".join(map(str, seeds))]
        if holes.any():
            inpaint.main([shots, name] + inp)
        else:
            shutil.copy(base + ".ppm", "%s.s%d.ppm" % (base, seeds[0]))
        scores = {}
        if len(seeds) > 1:
            if clip is None:
                clip = Clip()
            for s in seeds:
                scores[s] = clip.score(inpaint.read_pnm("%s.s%d.ppm" % (base, s)), holes, ox, inpaint.W0)
        order = sorted(seeds, key=lambda s: -scores.get(s, 0))
        sheet(shots, name, order)
        rec = {"reproject": rep, "inpaint": opt, "rebuilt": round(float(share), 3),
               "order": order, "clip": {str(s): round(v, 4) for s, v in scores.items()}}
        with open(os.path.join(shots, name + ".batch.json"), "w") as f:
            json.dump(rec, f)
        print("%s: done in %.0f s (%d of %d), rebuilt %d%%, seeds first-sorted %s" % (
            name, time.time() - t0, k + 1, len(todo), share * 100, order), flush=True)
    return 0


# ---------------------------------------------------------------- pick

def pick(shots, recipes, picks=None):
    chosen = {}
    if picks:
        for line in open(picks):
            line = line.split()
            if len(line) == 2:
                chosen[line[0]] = line[1]
    have = set()
    if os.path.exists(recipes):
        for line in open(recipes):
            if line.startswith("# L") and "no seed held up" in line:
                have.add(line[2:].split(":")[0])        # left out on purpose
                continue
            line = line.split("#", 1)[0].split()
            if line:
                have.add(line[0])
    lines = []
    for f in sorted(os.listdir(shots)):
        if not f.endswith(".batch.json"):
            continue
        name = f[:-len(".batch.json")]
        if name in have:
            continue
        r = json.load(open(os.path.join(shots, f)))
        if picks and name not in chosen:
            continue                    # not looked at yet
        if chosen.get(name) == "none":
            lines.append("# %s: no seed held up; its bands stay black" % name)
            continue
        seed = int(chosen.get(name, r["order"][0]))
        lines.append("%-8s %-22s |  %s --seed=%d   # %s %s" % (
            name, " ".join(r["reproject"]), " ".join(r["inpaint"]), seed,
            "picked from" if name in chosen else "first-sorted", ",".join(map(str, r["order"]))))
    if lines:
        with open(recipes, "a") as f:
            f.write("\n# Added by tools/extension_batch.py pick: look at SHOTS/review.\n" + "\n".join(lines) + "\n")
    print("%d recipe lines added to %s" % (len(lines), recipes))
    return 0


REVIEW_PAGE = """<!DOCTYPE html>
<html><head><meta charset="utf-8"><title>Extension art review</title><style>
body{background:#1b1b1b;color:#ddd;font:14px sans-serif;margin:16px}
h2{font-size:15px;margin:22px 0 6px}.seeds{display:flex;gap:6px;flex-wrap:wrap}
.seed{border:3px solid transparent;cursor:pointer;position:relative}
.seed img{display:block;width:427px}.seed span{position:absolute;left:4px;top:2px;background:#000a;padding:0 4px}
.seed.on{border-color:#4c4}.none{align-self:center;padding:8px 12px;border:3px solid #555;cursor:pointer}
.none.on{border-color:#c44}#out{position:fixed;right:12px;bottom:12px;width:300px;height:180px;background:#000;color:#cfc}
</style></head><body>
<p>Click the best seed of each shot, or "none" to leave its bands black. Your picks stay in this
browser. Copy the box at the bottom right into tools/extension_batch.py pick (a picks file).
Red lines in each picture mark the original's edges.</p>
%s
<textarea id="out" readonly></textarea>
<script>
const key="dke-ext-picks";let picks=JSON.parse(localStorage.getItem(key)||"{}");
function show(){document.querySelectorAll("[data-shot]").forEach(e=>e.classList.toggle("on",picks[e.dataset.shot]==e.dataset.seed));
 document.getElementById("out").value=Object.keys(picks).sort().map(k=>k+" "+picks[k]).join("\\n");}
document.querySelectorAll("[data-shot]").forEach(e=>e.onclick=()=>{picks[e.dataset.shot]=e.dataset.seed;
 localStorage.setItem(key,JSON.stringify(picks));show();});show();
</script></body></html>
"""


def review(shots, only):
    """SHOTS/review/index.html: every done shot's seeds whole, to click."""
    from PIL import Image, ImageDraw
    sys.path.insert(0, HERE)
    import inpaint
    out = os.path.join(shots, "review")
    os.makedirs(out, exist_ok=True)
    blocks = []
    for name in shot_list(shots, only):
        path = os.path.join(shots, name + ".batch.json")
        if not os.path.exists(path):
            continue
        r = json.load(open(path))
        cells = []
        for s in r["order"]:
            im = Image.fromarray(inpaint.read_pnm(os.path.join(shots, "%s.wide.s%d.ppm" % (name, s))))
            ox = (im.size[0] - inpaint.W0) // 2
            d = ImageDraw.Draw(im)
            for x in (ox - 1, ox + inpaint.W0):
                d.line([(x, 0), (x, im.size[1])], fill=(200, 0, 0))
            im.save(os.path.join(out, "%s.s%d.jpg" % (name, s)), quality=88)
            cells.append('<div class="seed" data-shot="%s" data-seed="%d"><img src="%s.s%d.jpg" loading="lazy">'
                         '<span>seed %d</span></div>' % (name, s, name, s, s))
        cells.append('<div class="none" data-shot="%s" data-seed="none">none</div>' % name)
        blocks.append('<h2>%s <small>(rebuilt %d%%, %s)</small></h2><div class="seeds">%s</div>'
                      % (name, r["rebuilt"] * 100, " ".join(r["inpaint"]), "".join(cells)))
    with open(os.path.join(out, "index.html"), "w") as f:
        f.write(REVIEW_PAGE % "\n".join(blocks))
    print("%d shots in %s" % (len(blocks), os.path.join(out, "index.html")))
    return 0


def main(argv):
    args = [a for a in argv if not a.startswith("--")]
    opts = dict(a[2:].split("=", 1) if "=" in a else (a[2:], "1") for a in argv if a.startswith("--"))
    if len(args) >= 3 and args[0] == "capture":
        return capture(args[1], args[2], set(args[3:]))
    if len(args) >= 2 and args[0] == "run":
        gentle(argv)
        return run(args[1], set(args[2:]), opts)
    if len(args) in (3, 4) and args[0] == "pick":
        return pick(args[1], args[2], args[3] if len(args) == 4 else None)
    if len(args) >= 2 and args[0] == "review":
        return review(args[1], set(args[2:]))
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
