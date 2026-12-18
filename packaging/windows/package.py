# SPDX-License-Identifier: GPL-2.0-or-later
"""Compile a per-user NSIS installer for the exact staged tree."""
from pathlib import Path
import argparse
import hashlib
import os
import re
import subprocess

parser = argparse.ArgumentParser()
parser.add_argument("work", type=Path)
parser.add_argument("stage", type=Path)
parser.add_argument("output", type=Path)
parser.add_argument("--tree", default="HEAD")
args = parser.parse_args()
work, stage, output = args.work.resolve(), args.stage.resolve(), args.output.resolve()
repo = Path(__file__).resolve().parents[2]
tools = work / "pack-tools"
nsis = tools / "nsis/ucrt64/bin/makensis.exe"
version_file = work / "release-build/core/version.h"
version = re.search(r'OKULAR_VERSION_STRING "([0-9.]+)"', version_file.read_text()).group(1)
output.mkdir(exist_ok=True, parents=True)
setup = output / f"one-look-{version}-windows-x64-setup.exe"

for name in ("bin/one-look.exe", "bin/okular-markdown/node.exe", "bin/okular-markdown/chromium/chrome.exe",
             "LibreOffice/program/soffice.exe", "share/qt6/plugins/okular_generators/okularGenerator_office.dll",
             "bin/data/locale/zh_CN/LC_MESSAGES/okular.mo", "licenses/Chromium-CREDITS.html"):
    if not (stage / name).is_file():
        raise FileNotFoundError(name)
subprocess.run(["git", "archive", "--format=zip", "--prefix=one-look/", "-o", stage / "licenses/one-look-source.zip",
                args.tree], cwd=repo, check=True)
files, dirs, size = [], [], 0
# LibreOffice initializes these empty runtime directories on first use.
runtime_dirs = {r"LibreOffice\share\fonts\truetype", r"LibreOffice\share\fonts",
                r"LibreOffice\share\uno_packages\cache\uno_packages",
                r"LibreOffice\share\uno_packages\cache", r"LibreOffice\share\uno_packages"}
for p in sorted(stage.rglob("*")):
    name = str(p.relative_to(stage)).replace("$", "$$")
    if p.is_symlink() or len(name) > 180 or name.endswith((".msi", ".pdb", ".sqlite", ".pyc")):
        raise ValueError(f"Unexpected payload entry: {name}")
    if p.is_file():
        size += p.stat().st_size
        if name.startswith("LibreOffice\\") and p.suffix == ".py":
            cache = Path(name).parent / "__pycache__"
            runtime_dirs.add(str(cache))
            files.append(f'Delete "$INSTDIR\\{cache}\\{p.stem}.cpython-*.pyc"')
        files.append(f'Delete "$INSTDIR\\{name}"')
    else:
        dirs.append(f'RMDir "$INSTDIR\\{name}"')
runtime = [f'RMDir "$INSTDIR\\{name}"' for name in sorted(runtime_dirs, reverse=True)]
remove = tools / "remove.nsh"
remove.write_text("\n".join(files + runtime + dirs[::-1]) + "\n", encoding="utf-8-sig")
types = tools / "supported.nsh"
extensions = "pdf ps eps djvu djv tiff tif xps oxps png jpg jpeg bmp gif epub fb2 mobi cbz cbr txt md markdown doc docx ppt pptx xls xlsx".split()
types.write_text("".join('WriteRegStr HKCU "${OPENKEY}\\SupportedTypes" ".' + ext + '" ""\n' for ext in extensions), encoding="utf-8-sig")
print(f"{len(files)} removal entries, {size:,} bytes", flush=True)
env = os.environ.copy()
env["PATH"] = str(work / "ucrt64/bin") + os.pathsep + env["PATH"]
env["NSISDIR"] = str(tools / "nsis/ucrt64/share/nsis")
subprocess.run([nsis, "/V3", "/INPUTCHARSET", "UTF8", f"/DVERSION={version}",
                "/DFILEVERSION=" + ".".join(str(int(i)) for i in version.split(".")) + ".0",
                f"/DOUTPUT={setup}", f"/DSTAGE={stage}", f"/DTYPES={types}", f"/DREMOVE={remove}",
                f"/DKIB={(size+1023)//1024}", f"/DICONFILE={work / 'release-build/shell/okular_SRCS.ico'}",
                Path(__file__).with_name("one-look.nsi").resolve()], env=env, check=True)
with setup.open("rb") as src:
    digest = hashlib.file_digest(src, "sha256").hexdigest()
setup.with_suffix(".exe.sha256").write_text(f"{digest}  {setup.name}\n", encoding="ascii")
print(setup, digest)
