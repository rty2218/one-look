#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
set -euo pipefail
app=$1
work=$(mktemp -d)
bin="$app/Contents/MacOS"
arch=$(uname -m)
# Test the deployed binaries and data without falling back to the SDK.
unset DYLD_LIBRARY_PATH DYLD_FRAMEWORK_PATH DYLD_FALLBACK_LIBRARY_PATH DYLD_FALLBACK_FRAMEWORK_PATH QT_PLUGIN_PATH QML_IMPORT_PATH ONE_LOOK_SOFFICE
export ONE_LOOK_OFFLINE=1
export PATH=/usr/bin:/bin:/usr/sbin:/sbin
export QT_QPA_PLATFORM=offscreen
lipo "$bin/okular" -verify_arch "$arch"
"$bin/okular" --version
for check in officetest richmarkdowntest; do
  QT_PLUGIN_PATH="$app/Contents/PlugIns" "$bin/$check" -o -,txt | tee "$work/$check.log"
  grep -q '0 failed, 0 skipped' "$work/$check.log"
  rm "$bin/$check"
done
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
unset QT_QPA_PLATFORM
open -n "$app"
sleep 5
pgrep -f "$bin/okular" >/dev/null
pkill -TERM -f "^$bin/okular" || true
