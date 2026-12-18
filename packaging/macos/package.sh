#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
set -euo pipefail
sdk=$1
prefix=$2
out=$3
mkdir -p "$out"
work=$(mktemp -d)
app="$work/one look.app"
python3 packaging/macos/bundle.py "$sdk" "$prefix" "$app"
bash packaging/macos/engines.sh "$app" "$prefix"
bash packaging/macos/verify.sh "$app"
bash packaging/macos/dmg.sh "$app" "$out"
