#!/usr/bin/env python3
"""List a game folder for the web page's ?data=<folder> option.

    web_index.py <game folder>      writes <game folder>/index.json

For playing your own copy from your own web server without importing it into
the browser. Do not put game files on a public site.
"""

import json
import os
import re
import sys

KEEP = re.compile(r'^((DATAS|DIALOG/(L\d\d|LCO)|SC|BIGANIMS|PERSOS|ANM|WAV|OBJETS|HELP|SAVE)/.*'
                  r'|DKE\.CFG|DKEGAME\.CFG)$')

root = sys.argv[1]
index = {}
for folder, _, names in os.walk(root, followlinks=True):
    for name in names:
        path = os.path.relpath(os.path.join(folder, name), root).replace(os.sep, '/')
        if KEEP.match(path.upper()) and name != '.DS_Store':
            index[path] = os.path.getsize(os.path.join(folder, name))
with open(os.path.join(root, 'index.json'), 'w', encoding='utf-8') as f:
    json.dump(index, f)
print('%d files, %d MB' % (len(index), sum(index.values()) // 1000000))
