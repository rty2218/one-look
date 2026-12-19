#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
set -euo pipefail
app=$1
prefix=$2
helpers="$app/Contents/Helpers"
resources="$app/Contents/Resources"
cache="$HOME/Library/Caches/one-look-engines"
mkdir -p "$helpers" "$cache"
arch=$(uname -m)
version=159.0.8154.107-1.1
case "$arch" in
  arm64)
    office=aarch64
    lo_hash=66524a2350123ab7dfd48c76be86f3e8e371fb2e2acb606cd0e734e9aa455454
    browser_hash=a8317876f4aa44ea96097ad82989ac209b059c3055c84799a45126946d6539bb
    ;;
  x86_64)
    office=x86-64
    lo_hash=b9d0061af6f447c2aa3a866a11a77d66e56fe1b7cbd7020442ade7a92a3a6f6b
    browser_hash=87daaaa63068967e469b3769263fd21d9257cdace246301715cfa8f74b4fa3fd
    ;;
  *) exit 1 ;;
esac

extract_app() (
  set -euo pipefail
  local dest="$cache/$1-$arch-$2.dmg" checksum=$2 appname=$1 url
  shift 2
  for url in "$@"; do
    if [[ -f "$dest" ]] && echo "$checksum  $dest" | shasum -a 256 -c -; then break; fi
    curl -fLsS --connect-timeout 20 --retry 2 --max-time 300 "$url" -o "$dest" || continue
  done
  echo "$checksum  $dest" | shasum -a 256 -c -
  mountpoint=$(mktemp -d)
  hdiutil attach -readonly -nobrowse -noautoopen -mountpoint "$mountpoint" "$dest"
  trap 'hdiutil detach "$mountpoint" || hdiutil detach -force "$mountpoint"' EXIT
  # Disk images may carry a custom Finder icon/resource fork, which
  # invalidates strict verification when nested in another application.
  ditto --noqtn --norsrc --noextattr --noacl "$mountpoint/$appname.app" "$helpers/$appname.app"
)

relative="26.8.3/mac/$(if [[ $arch == arm64 ]]; then echo aarch64; else echo x86_64; fi)/LibreOffice_26.8.3_MacOS_$office.dmg"
extract_app LibreOffice "$lo_hash" \
  "https://download.documentfoundation.org/libreoffice/stable/$relative" \
  "https://downloadarchive.documentfoundation.org/libreoffice/old/$relative"
extract_app Chromium "$browser_hash" \
  "https://github.com/ungoogled-software/ungoogled-chromium-macos/releases/download/$version/ungoogled-chromium_$version""_$arch-macos.dmg"

cp "$(command -v node)" "$helpers/node"
for exe in "$helpers/node" "$helpers/Chromium.app/Contents/MacOS/Chromium" "$helpers/LibreOffice.app/Contents/MacOS/soffice"; do
    lipo "$exe" -verify_arch "$arch"
done
ditto "$prefix/bin/okular-markdown" "$resources/okular-markdown"
(
    cd "$resources/okular-markdown"
    # Use the same npm version as the verified Windows renderer lockfile.
    npx --yes npm@11.11.0 ci --ignore-scripts --no-bin-links --no-audit --no-fund
)
mkdir -p "$resources/licenses"
ditto LICENSES "$resources/licenses/one-look"
git archive --format=zip --prefix=one-look/ -o "$resources/licenses/one-look-source.zip" HEAD
curl -fsSL --retry 3 "https://raw.githubusercontent.com/nodejs/node/$(node -v)/LICENSE" -o "$resources/licenses/Node-LICENSE.txt"
curl -fsSL --retry 3 "https://raw.githubusercontent.com/chromium/chromium/main/LICENSE" -o "$resources/licenses/Chromium-LICENSE.txt"
(
    cd "$resources/okular-markdown"
    "$helpers/node" --input-type=module <<'JS'
import {chromium} from 'playwright-core';
import path from 'node:path';
import fs from 'node:fs';
const browser=await chromium.launch({executablePath:path.resolve('../../Helpers/Chromium.app/Contents/MacOS/Chromium'), chromiumSandbox:true});
try {
    const page=await browser.newPage();
    await page.goto('chrome://credits/');
    fs.writeFileSync('../licenses/Chromium-CREDITS.html',await page.content());
} finally { await browser.close(); }
JS
)
