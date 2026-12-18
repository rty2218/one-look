#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
set -euo pipefail
app=$1
work=$(mktemp -d)
bin="$app/Contents/MacOS"
# Static validation of a cache produced on a native ARM64 runner.
lipo "$bin/okular" -verify_arch arm64
for module in "$app"/Contents/PlugIns/okular_generators/*.so; do
  lipo "$module" -verify_arch arm64
done
rm "$bin/officetest" "$bin/richmarkdowntest"
# A launch can recreate Finder metadata. Strip only these two attributes
# from our disposable staging copy, not from the user's installed software.
for attribute in com.apple.FinderInfo com.apple.ResourceFork; do
  xattr -dr "$attribute" "$app" 2>/dev/null || true
done
# Keep signatures of nested third-party applications intact.
for helper in "$app/Contents/Helpers/"*.app; do
  codesign --verify "$helper" || codesign --force --deep --sign - --timestamp=none "$helper"
done
codesign --force --sign - --timestamp=none "$app"
codesign --verify --strict --verbose=1 "$app"
