# SPDX-License-Identifier: GPL-2.0-or-later
"""Assemble a relocatable Windows x64 runtime from an installed Release build."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import argparse
import hashlib
import os
import re
import shutil
import subprocess
import zipfile

CHROMIUM_SHA256 = "2d0d7967644adf1c96c668bb998fef14ff631c7cfc6ccd9af451a7dd49326d83"
parser = argparse.ArgumentParser()
parser.add_argument("work", type=Path)
parser.add_argument("stage", type=Path)
parser.add_argument("--tree", default="HEAD", help="Git tree of the matching application sources")
parser.add_argument("--browser-only", action="store_true", help="Complete a stage made with --defer-browser")
parser.add_argument("--defer-browser", action="store_true")
args = parser.parse_args()
work, stage = args.work.resolve(), args.stage.resolve()
repo = Path(__file__).resolve().parents[2]
sdk, prefix, tools = work / "ucrt64", work / "release-install", work / "pack-tools"
binary = stage / "bin"
plugins = stage / "share/qt6/plugins"
notices = stage / "licenses"
markdown = binary / "okular-markdown"


def copy(src, dest):
    dest.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(src, dest)


def copytree(src, dest, skip=None):
    if not src.is_dir():
        raise FileNotFoundError(src)
    for path in src.rglob("*"):
        rel = path.relative_to(src)
        if path.is_file() and not path.is_symlink() and not (skip and skip(rel)):
            copy(path, dest / rel)


def imports(path):
    result = subprocess.check_output(["objdump.exe", "-p", path], stderr=subprocess.DEVNULL)
    return {item.decode("ascii").lower() for item in re.findall(rb"DLL Name:\s*(\S+)", result)}


def dependencies():
    # The SDK also contains compilers, SQL clients and unrelated tools.
    # Start from the application, helper programs and plugins, and follow PE imports.
    available = {f.name.lower(): f for f in (sdk / "bin").glob("*.dll")}
    todo = list(binary.glob("*.exe")) + list(binary.glob("*.dll")) + list(plugins.parent.rglob("*.dll"))
    known = {f.name.lower() for f in todo}
    system = Path(os.environ["SystemRoot"]) / "System32"
    missing = set()
    with ThreadPoolExecutor(8) as pool:
        while todo:
            required = set().union(*pool.map(imports, todo))
            todo = []
            for name in sorted(required - known):
                known.add(name)
                if name in available:
                    src = available[name]
                    copy(src, binary / src.name)
                    todo.append(src)
                elif not name.startswith(("api-ms-", "ext-ms-")) and not (system / name).is_file():
                    missing.add(name)
    if missing:
        raise RuntimeError("Unresolved DLLs: " + ", ".join(sorted(missing)))
    print("Runtime DLLs:", len(list(binary.glob("*.dll"))), flush=True)


def stage_reader():
    if stage.exists():
        raise FileExistsError("Use a new, empty staging path")
    for name in ("one-look.exe", "libOkular6Core.dll"):
        copy(prefix / "bin" / name, binary / name)
    copytree(prefix / "bin/data", binary / "data")
    copytree(prefix / "share/qt6/plugins", plugins)
    assert (plugins / "kf6/parts/okularpart.dll").exists()
    assert len(list((plugins / "okular_generators").glob("*.dll"))) == 16
    for name in ("kioworker.exe", "kbuildsycoca6.exe", "kconf_update.exe", "gswin64c.exe", "gswin32c.exe",
                 "libssl-4-x64.dll", "libcrypto-4-x64.dll", "libsqlite3-0.dll", "nssckbi.dll", "softokn3.dll",
                 "freebl3.dll", "ssl3.dll", "smime3.dll"):
        copy(sdk / "bin" / name, binary / name)
    for folder in ("generic", "iconengines", "imageformats", "kf6", "multimedia", "networkinformation",
                   "platforms", "styles", "texttospeech", "tls"):
        copytree(sdk / "share/qt6/plugins" / folder, plugins / folder,
                 lambda rel: rel.suffix != ".dll" or "mock" in rel.name or rel.parts[0] == "sonnet")
    copy(sdk / "share/qt6/plugins/kiconthemes6/iconengines/KIconEnginePlugin.dll", plugins / "iconengines/KIconEnginePlugin.dll")
    copy(sdk / "share/qt6/plugins/sqldrivers/qsqlite.dll", plugins / "sqldrivers/qsqlite.dll")
    for module in ("Qt", "QtCore", "QtNetwork", "QtQml", "QtQuick", "Qt5Compat", "org"):
        copytree(sdk / "share/qt6/qml" / module, plugins.parent / "qml" / module,
                 lambda rel: rel.suffix == ".qmltypes" or "tooling" in rel.parts)
    dependencies()
    for folder in ("color-schemes", "kf6", "kstyle", "icons/breeze"):
        copytree(sdk / "bin/data" / folder, binary / "data" / folder)
    for folder in ("poppler", "djvu", "ghostscript"):
        copytree(sdk / "share" / folder, stage / "share" / folder, lambda rel: "doc" in rel.parts)
    copytree(sdk / "share/qt6/translations", stage / "share/qt6/translations", lambda rel: not rel.name.startswith("qt") or rel.suffix != ".qm")
    (binary / "qt.conf").write_text("[Paths]\nPrefix=..\nPlugins=share/qt6/plugins\nTranslations=share/qt6/translations\nQmlImports=share/qt6/qml\n", encoding="ascii")
    copytree(sdk / "share/licenses", notices / "msys2")
    copytree(repo / "LICENSES", notices / "one-look")
    copy(work / "packages.json", notices / "sdk-packages.json")
    copy(repo / "packaging/windows/NOTICE.txt", notices / "NOTICE.txt")
    subprocess.run(["git", "archive", "--format=zip", "--prefix=one-look/", "-o", notices / "one-look-source.zip", args.tree], cwd=repo, check=True)


def stage_markdown():
    def skip(rel):
        if ".bin" in rel.parts or rel.name in (".okular-lock", ".package-lock.json") or rel.suffix in (".map", ".ts"):
            return True
        # These large libraries are injected by filename, not imported as modules.
        if rel.parts[0] == "node_modules" and len(rel.parts) > 2 and rel.parts[1] in ("mermaid", "mathjax"):
            if rel.name.lower().startswith(("license", "notice", "copyright", "package.json")):
                return False
            return rel.as_posix() not in ("node_modules/mermaid/dist/mermaid.min.js", "node_modules/mathjax/es5/tex-svg-full.js")
        return False
    copytree(prefix / "bin/okular-markdown", markdown, skip)
    copy(Path(shutil.which("node.exe")), markdown / "node.exe")
    copy(tools / "Node-LICENSE.txt", notices / "Node-LICENSE.txt")


def stage_office():
    # Use an administrative image. Do not package transient fonts, profiles,
    # installed user extensions or an extra copy of the MSI.
    root = work / "one-look/LibreOffice"
    dest = stage / "LibreOffice"
    def skip(rel):
        return (rel.parts[0] in ("System", "System64") or rel.suffix.lower() in (".msi", ".pyc")
                or rel.parts[:3] == ("share", "fonts", "truetype") or "__pycache__" in rel.parts)
    copytree(root, dest, skip)
    copytree(root / "System64", dest / "program")
    assert (dest / "program/soffice.exe").is_file()
    assert (dest / "program/vcruntime140_1.dll").is_file()


def stage_browser():
    archive = tools / "chromium.zip"
    with archive.open("rb") as f:
        if hashlib.file_digest(f, "sha256").hexdigest() != CHROMIUM_SHA256:
            raise ValueError("Unexpected Chromium build or incomplete download")
    dest = markdown / "chromium"
    dest.mkdir(parents=True)
    with zipfile.ZipFile(archive) as z:
        root = next(p for p in z.namelist() if Path(p).name == "chrome.exe").removesuffix("chrome.exe")
        for item in z.infolist():
            if not item.filename.startswith(root) or item.is_dir():
                continue
            target = (dest / item.filename.removeprefix(root)).resolve()
            if not target.is_relative_to(dest):
                raise ValueError("Unexpected archive path")
            target.parent.mkdir(parents=True, exist_ok=True)
            with z.open(item) as src, target.open("xb") as out:
                shutil.copyfileobj(src, out)
    copy(tools / "Chromium-LICENSE.txt", notices / "Chromium-LICENSE.txt")
    assert (dest / "chrome.exe").is_file()
    # Capture the notices from the exact browser build used for rendering.
    subprocess.run([markdown / "node.exe", "--input-type=module", "-e", """
        import {chromium} from 'playwright-core';
        import path from 'node:path';
        import fs from 'node:fs';
        const b=await chromium.launch({executablePath:path.resolve('chromium/chrome.exe'),chromiumSandbox:true,headless:true});
        try {
            const p=await b.newPage();
            await p.goto('chrome://credits/');
            const html=await p.content();
            if (html.length < 100000) throw Error('Missing browser credits');
            fs.writeFileSync('../../licenses/Chromium-CREDITS.html', html);
        } finally { await b.close(); }
    """], cwd=markdown, check=True, timeout=60)


if not args.browser_only:
    stage_reader()
    stage_markdown()
    stage_office()
if not args.defer_browser:
    stage_browser()
print(stage, flush=True)
