#!/usr/bin/env python3
"""Make the extension art of every shot a recipe file lists, and the pack.

    python tools/extension_build.py RECIPES SHOTS PACK [NAME ...]

    RECIPES  one line a shot: the name, tools/reproject.py's options, a
             "|", then tools/inpaint.py's options. "#" starts a comment.
                 L01LC2  --floor=6000 --open=5  |  --strength=0.6 --seed=6
    SHOTS    the folder `DKE_EXTSHOTS=SHOTS ./dke` wrote
    PACK     the pack to write, such as bin/game/extension.pak
    NAME     only (re)make these shots; the pack still gets every shot of
             the recipes, from what SHOTS holds

Run it with a Python that has numpy, torch and diffusers (such as
Sanitarium's .venv-outpaint): it runs the two tools with the same Python.
Each shot's line goes into the pack as its record. See docs/widescreen.md.
"""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))


def read_recipes(path):
    recipes = []
    for line in open(path):
        line = line.split("#", 1)[0].strip()
        if not line:
            continue
        name, rest = line.split(None, 1)
        rep, _, inp = rest.partition("|")
        recipes.append((name, rep.split(), inp.split()))
    return recipes


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 2
    recipes_path, shots, pack = argv[:3]
    only = set(argv[3:])
    recipes = read_recipes(recipes_path)
    specs = []
    for name, rep, inp in recipes:
        if not only or name in only:
            for tool, opts in (("reproject.py", rep), ("inpaint.py", inp)):
                cmd = [sys.executable, os.path.join(HERE, tool), shots, name] + opts
                print("$", " ".join(cmd[1:]), flush=True)
                subprocess.run(cmd, check=True)
        specs.append("%s=reproject %s, inpaint %s" % (name, " ".join(rep), " ".join(inp)))
    subprocess.run([sys.executable, os.path.join(HERE, "extension_pack.py"), "build", pack, shots] + specs,
                   check=True)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
