# SPDX-License-Identifier: GPL-2.0-or-later
"""Restore only the verified binaries from the KDE Craft Qt 6 SDK."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import hashlib
import platform
import shutil
import subprocess
import sys

arch = platform.machine()
if platform.system() != "Darwin" or arch not in ("arm64", "x86_64"):
    raise SystemExit("Run on a native macOS builder")
root = Path(sys.argv[1]).resolve()
cache = Path.home() / "Library/Caches/one-look"
base = f"https://files.kde.org/craft/Qt6/26.12/macos/clang/{arch}/RelWithDebInfo"
unpack = shutil.which("7zz") or shutil.which("7z")
if not unpack:
    raise SystemExit("Install sevenzip")
root.mkdir(parents=True, exist_ok=True)
cache.mkdir(parents=True, exist_ok=True)


def valid(path, digest):
    if not path.is_file():
        return False
    h = hashlib.sha256()
    with path.open("rb") as src:
        for chunk in iter(lambda: src.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest() == digest


def fetch(line):
    digest, name = line.split()
    target = cache / Path(name).name
    if not valid(target, digest):
        subprocess.run(["curl", "-fsSL", "--retry", "3", "--connect-timeout", "15",
                        "--max-time", "240", f"{base}/{name}", "-o", target], check=True)
        if not valid(target, digest):
            raise ValueError(f"Checksum mismatch: {name}")
    return target


packages = Path(__file__).with_name(arch + ".lock").read_text().splitlines()
with ThreadPoolExecutor(8) as workers:
    for path in workers.map(fetch, packages):
        print("Installing", path.name, flush=True)
        with subprocess.Popen([unpack, "x", "-so", path], stdout=subprocess.PIPE) as stream:
            subprocess.run(["tar", "-xf", "-", "-C", root], stdin=stream.stdout, check=True)
            if stream.wait():
                raise RuntimeError(path)
# Craft writes its original prefix into some pkg-config and CMake files.
for pattern in ("*.pc", "*.cmake", "*.prl"):
    for f in root.rglob(pattern):
        raw = f.read_bytes()
        prefix = b"/Users/gitlab/workspace/builds/GZwHuM5xu/0/sysadmin/craft-ci/macos-" + (b"arm" if arch == "arm64" else b"64") + b"-clang"
        if prefix in raw:
            f.write_bytes(raw.replace(prefix, bytes(root)))
