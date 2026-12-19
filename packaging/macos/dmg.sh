#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
set -euo pipefail
app=$1
out=$2
mkdir -p "$out"
work=$(mktemp -d)
arch=$(uname -m)
image="$work/volume"
mkdir "$image"
mv "$app" "$image/"
ln -s /Applications "$image/Applications"
dmg="$out/one-look-macOS-$arch.dmg"
hdiutil create -quiet -fs HFS+ -volname "one look" -format UDZO -srcfolder "$image" "$dmg"
hdiutil verify "$dmg"
(cd "$out" && shasum -a 256 "$(basename "$dmg")" > "$(basename "$dmg").sha256")
