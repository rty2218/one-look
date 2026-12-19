#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
set -euo pipefail
cd "$(dirname "$0")/.."
if [[ $(uname -s) != Darwin ]]; then
  echo "Use this entry point on macOS. For Windows see packaging/windows/README.md." >&2
  exit 1
fi
mode=${1:-run}
case "$mode" in run|--verify|--debug|--logs|--telemetry) ;; *) echo "Usage: $0 [--verify|--debug|--logs|--telemetry]" >&2; exit 2 ;; esac
arch=$(uname -m)
root="$PWD/build-macos-$arch"
app="$root/one look.app"
exe="$app/Contents/MacOS/okular"
# Stop only the current checkout's previous development launch.
if [[ -x "$exe" ]]; then
  for pid in $(pgrep -x okular || true); do
    if [[ $(ps -p "$pid" -o comm=) == "$exe" ]]; then kill -TERM "$pid"; fi
  done
fi
mkdir -p "$root"
python3 packaging/macos/sdk.py "$root/sdk"
bash packaging/macos/spectre.sh "$root/sdk"
bash packaging/macos/build.sh "$root/sdk" "$root/build" "$root/install"
bash packaging/macos/package.sh "$root/sdk" "$root/install" "$root"
mount=$(mktemp -d)
hdiutil attach -readonly -nobrowse -mountpoint "$mount" "$root/one-look-macOS-$arch.dmg"
trap 'hdiutil detach "$mount"' EXIT
if [[ -e "$app" ]]; then mv "$app" "$root/old-$(date +%s).app"; fi
ditto "$mount/one look.app" "$app"
if [[ "$mode" == --debug ]]; then exec lldb -- "$exe"; fi
open -n "$app"
case "$mode" in
  --verify) sleep 5; pgrep -x okular >/dev/null ;;
  --logs) log stream --style compact --predicate 'process == "okular"' ;;
  --telemetry) log stream --style compact --predicate 'subsystem == "io.github.rty2218.one-look"' ;;
esac
