#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
set -euo pipefail
sdk=$1
prefix=$2
out=$3
mkdir -p "$out"
work=$(mktemp -d)
app="$work/one look.app"
bin="$app/Contents/MacOS"
arch=$(uname -m)
python3 packaging/macos/bundle.py "$sdk" "$prefix" "$app"
bash packaging/macos/engines.sh "$app" "$prefix"
# Test the deployed binaries and data without falling back to the SDK.
unset DYLD_LIBRARY_PATH DYLD_FRAMEWORK_PATH DYLD_FALLBACK_LIBRARY_PATH DYLD_FALLBACK_FRAMEWORK_PATH QT_PLUGIN_PATH QML_IMPORT_PATH ONE_LOOK_SOFFICE
export ONE_LOOK_OFFLINE=1
export PATH=/usr/bin:/bin:/usr/sbin:/sbin
export QT_QPA_PLATFORM=offscreen
lipo -verify_arch "$arch" "$bin/okular"
"$bin/okular" --version
for check in officetest richmarkdowntest; do
  QT_PLUGIN_PATH="$app/Contents/PlugIns" "$bin/$check" -o -,txt | tee "$work/$check.log"
  grep -q '0 failed, 0 skipped' "$work/$check.log"
  rm "$bin/$check"
done
# Keep signatures of nested third-party applications intact.
for helper in "$app/Contents/Helpers/"*.app; do
  codesign --verify "$helper" || codesign --force --deep --sign - --timestamp=none "$helper"
done
codesign --force --sign - --timestamp=none "$app"
codesign --verify --strict --verbose=2 "$app"
unset QT_QPA_PLATFORM
open -n "$app"
sleep 5
pgrep -f "$bin/okular" >/dev/null
pkill -TERM -f "^$bin/okular" || true
image="$work/volume"
mkdir "$image"
mv "$app" "$image/"
ln -s /Applications "$image/Applications"
dmg="$out/one-look-macOS-$arch.dmg"
hdiutil create -quiet -fs HFS+ -volname "one look" -format UDZO -srcfolder "$image" "$dmg"
hdiutil verify "$dmg"
(cd "$out" && shasum -a 256 "$(basename "$dmg")" > "$(basename "$dmg").sha256")
