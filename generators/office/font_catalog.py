# SPDX-License-Identifier: GPL-2.0-or-later
"""Refresh the bundled OFL index from a reviewed GitHub recursive tree response.

Usage: python font_catalog.py tree.json
GET https://api.github.com/repos/google/fonts/git/trees/main?recursive=1
Only this index ships with the application. Fonts and their individual licenses
are fetched together by Git object ID as needed.
"""
from pathlib import Path
import json
import re
import sys

tree = json.loads(Path(sys.argv[1]).read_text(encoding="utf-8"))
if tree["truncated"]:
    raise ValueError("Incomplete font tree")
entries = {entry["path"]: entry for entry in tree["tree"] if entry["type"] == "blob"}


def asset(path):
    entry = entries[path]
    return f"{path.split('/')[-1]}:{entry['size']}:{entry['sha']}"


with Path(__file__).with_name("font-catalog.tsv").open("w", encoding="ascii", newline="\n") as out:
    print(tree["sha"], file=out)
    for path in sorted(entries):
        if not re.fullmatch(r"ofl/[a-z0-9]+/OFL.txt", path):
            continue
        folder = path[:-7]
        faces = [name for name in entries if name.startswith(folder)
                 and re.fullmatch(r"[\w,\[\]-]+\.ttf", name[len(folder):])
                 and re.fullmatch(r"[^-]+(?:-(?:Regular|Bold|Italic|BoldItalic))?(?:\[.*\])?\.ttf", name[len(folder):])]
        if faces:
            print(folder.split("/")[1], asset(path), *map(asset, faces), sep="\t", file=out)
