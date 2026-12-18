# SPDX-License-Identifier: GPL-2.0-or-later
"""Collect one look and the transitive Mach-O dependencies of its plugins."""
from collections import deque
from pathlib import Path
import platform
import plistlib
import re
import shutil
import subprocess
import sys

sdk, prefix, app = (Path(arg).resolve() for arg in sys.argv[1:])
arch = platform.machine()
source = prefix / "bin/okular.app"
subprocess.run(["ditto", source, app], check=True)
contents = app / "Contents"
frameworks = contents / "Frameworks"
plugins = contents / "PlugIns"
resources = contents / "Resources"
bin_dir = contents / "MacOS"
for directory in [frameworks, plugins, resources, bin_dir, contents / "Helpers"]:
    directory.mkdir(exist_ok=True)
plist = contents / "Info.plist"
info = plistlib.loads(plist.read_bytes())
info.update(CFBundleName="one look", CFBundleDisplayName="one look", CFBundleIdentifier="io.github.rty2218.one-look",
            NSHighResolutionCapable=True, CFBundleDevelopmentRegion="en", CFBundleLocalizations=["en", "zh-Hans", "zh-Hant"])
plist.write_bytes(plistlib.dumps(info))
main = bin_dir / info["CFBundleExecutable"]
assert main.is_file(), main


def merge(src, dest):
    if src.is_dir():
        shutil.copytree(src, dest, symlinks=True, dirs_exist_ok=True, ignore=shutil.ignore_patterns("*.prl", "*.dSYM", "*.a", "*.la", "Headers", "PrivateHeaders"))


for part in ("locale", "icons", "color-schemes", "kf6", "poppler", "mime", "djvu", "ghostscript", "config.kcfg", "okular"):
    for base in (sdk, prefix):
        merge(base / "share" / part, resources / part)
merge(sdk / "translations", resources / "Translations")
for d in ("platforms", "iconengines", "imageformats", "styles", "multimedia", "networkinformation", "tls", "texttospeech", "printsupport", "platformthemes", "sqldrivers", "kf6/kio", "kf6/urifilters", "kf6/kiconthemes"):
    merge(sdk / "plugins" / d, plugins / d)
# The application has no local KDE help book. The help:// and ghelp://
# workers require DocTools, an optional documentation SDK outside our bundle.
for module in (plugins / "kf6/kio").glob("*help.*"):
    if module.is_file():
        module.unlink()
for d in ("plugins", "lib/plugins"):
    merge(prefix / d, plugins)
for helper in ("kioworker", "kbuildsycoca6", "kconf_update", "gs"):
    for d in ("bin", "libexec", "lib/libexec", "libexec/kf6"):
        src = sdk / d / helper
        if src.is_file():
            shutil.copy2(src, bin_dir / helper)
            break
for name in ("officetest", "richmarkdowntest"):
    shutil.copy2(prefix / "bin" / name, bin_dir / name)
(resources / "qt.conf").write_text("[Paths]\nPlugins=PlugIns\nLibraries=Frameworks\nTranslations=Resources/Translations\n")
generators = list((plugins / "okular_generators").glob("*"))
print("Readers:", [p.name for p in generators], flush=True)
for needed in ("ghostview", "office", "poppler", "richmarkdown", "epub", "xps", "md", "txt", "comicbook", "kimgio", "tiff", "djvu", "mobi", "fb", "dvi", "fax"):
    if not any("Generator_" + needed + "." in p.name for p in generators):
        raise RuntimeError("Missing reader: " + needed)
assert list((plugins / "kf6/parts").glob("*okularpart*"))
assert list(plugins.rglob("*qcocoa*"))
assert list(resources.rglob("zh_CN/LC_MESSAGES/okular.mo"))


def output(*args):
    return subprocess.check_output(args, text=True).strip()


def sign(path):
    subprocess.run(["codesign", "--force", "--sign", "-", "--timestamp=none", path], check=True)


pending = deque([p for p in bin_dir.iterdir() if p.is_file()] +
                [p for p in plugins.rglob("*") if p.suffix in (".dylib", ".so") and not p.is_symlink()])
done = set()
roots = [prefix / "lib", sdk / "lib"]


def local_path(dep):
    if ".framework/" in dep:
        name = dep.split(".framework/")[0].split("/")[-1] + ".framework"
        tail = dep.split(".framework/", 1)[1]
        if not (frameworks / name).exists():
            merge(sdk / "lib" / name, frameworks / name)
        return frameworks / name / tail
    name = Path(dep).name
    target = frameworks / name
    if not target.exists():
        src = next((d / name for d in roots if (d / name).exists()), None)
        if not src:
            raise RuntimeError(f"Unresolved dependency {dep}")
        shutil.copy2(src, target)
    return target


while pending:
    path = pending.popleft().resolve(strict=True)
    if path in done:
        continue
    done.add(path)
    if not path.is_relative_to(contents):
        raise ValueError(path)
    deps = output("otool", "-arch", arch, "-L", path).splitlines()[1:]
    options = []
    if path.is_relative_to(frameworks) or path.name == "okularpart.dylib":
        options.extend(["-id", "@rpath/" + (str(path.relative_to(frameworks)) if path.is_relative_to(frameworks) else path.name)])
        deps = deps[1:]
    for line in deps:
        dep = line.strip().split(" (compatibility version")[0]
        if dep.startswith(("/System/", "/usr/lib/", "/Library/Apple/")):
            continue
        target = local_path(dep)
        pending.append(target)
        relative = "@rpath/" + str(target.relative_to(frameworks))
        if relative != dep:
            options.extend(["-change", dep, relative])
    paths = re.findall(r"cmd LC_RPATH\s+cmdsize \d+\s+path (.+?) \(offset", output("otool", "-l", path))
    for old in set(paths):
        if old.startswith("/") and not old.startswith(("/System/", "/usr/lib/")):
            options.extend(["-delete_rpath", old])
    if path.parent == bin_dir and "@executable_path/../Frameworks" not in paths:
        options.extend(["-add_rpath", "@executable_path/../Frameworks"])
    if options:
        path.chmod(0o755)
        subprocess.run(["install_name_tool", *options, path], check=True)
    # Signing CFBundleExecutable signs the entire bundle, including the test tools.
    if path != main:
        sign(path)

for fw in frameworks.glob("*.framework"):
    sign(fw)
sign(app)
print(f"Relocated and signed {len(done)} native binaries ({arch})", flush=True)
