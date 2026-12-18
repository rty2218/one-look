# SPDX-License-Identifier: GPL-2.0-or-later
"""Build the offline index from reviewed recursive GitHub tree responses.

Usage: python font_catalog.py DIRECTORY
For each repository below, save the response from
https://api.github.com/repos/OWNER/REPO/git/trees/REV?recursive=1 as REPO.json.
Use the immutable revisions in the index to reproduce the same catalog.
Only paths and Git blob IDs ship with the application.
"""
import json
from pathlib import Path
import re
import sys
from collections import defaultdict

repos = ["google/fonts", "adobe-fonts/source-han-sans", "adobe-fonts/source-han-serif",
         "notofonts/noto-cjk", "lxgw/LxgwWenKai", "lxgw/LxgwWenkaiGB", "lxgw/LxgwWenKaiTC"]


def write_source(out, repo):
    path = Path(sys.argv[1]) / (repo.split("/")[1] + ".json")
    tree = json.loads(path.read_text(encoding="utf-8"))
    if tree["truncated"]:
        raise ValueError("Incomplete font tree")
    entries = {e["path"]: e for e in tree["tree"] if e["type"] == "blob"}
    families = defaultdict(list)
    for name in sorted(entries):
        if not name.endswith((".ttf", ".otf")):
            continue
        folder, filename = name.rsplit("/", 1)
        if repo == "google/fonts":
            if not re.fullmatch(r"(?:ofl|apache|ufl)/[a-z0-9]+", folder):
                continue
            key = folder.split("/")[1]
            license_path = next((folder + "/" + n for n in ("OFL.txt", "LICENSE.txt", "LICENCE.txt") if folder + "/" + n in entries), None)
            if not license_path:
                continue
        else:
            key = filename.split("-")[0].lower()
            if repo.startswith("adobe-fonts/"):
                if not folder.startswith(("OTF/", "SubsetOTF/")):
                    continue
                license_path = "LICENSE.txt"
            elif repo.startswith("notofonts/"):
                if not re.fullmatch(r"(Sans|Serif)/(OTF/[A-Za-z]+|Mono)", folder):
                    continue
                license_path = folder.split("/")[0] + "/LICENSE"
            else:
                if folder != "fonts/TTF":
                    continue
                license_path = "OFL.txt"
        families[key, folder, license_path].append(name)

    def asset(name, relative):
        entry = entries[name]
        return f"{relative}:{entry['size']}:{entry['sha']}"

    print("@" + repo + "/" + tree["sha"], file=out)
    for (key, folder, license_path), names in sorted(families.items()):
        def order(name):
            suffix = Path(name).stem.split("[")[0].partition("-")[2]
            return (suffix not in ("", "Regular"), suffix not in ("Italic", "Bold", "BoldItalic"), name)
        faces = [asset(name, name.rsplit("/", 1)[1]) for name in sorted(names, key=order)]
        print(key, folder, asset(license_path, license_path), *faces, sep="\t", file=out)


with Path(__file__).with_name("font-catalog.tsv").open("w", encoding="ascii", newline="\n") as output:
    for source in repos:
        write_source(output, source)
