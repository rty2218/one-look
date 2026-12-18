#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
set -euo pipefail
sdk=$1
work=$(mktemp -d)
cd "$work"
curl -fsSL --retry 3 https://deb.debian.org/debian/pool/main/libs/libspectre/libspectre_0.2.12.orig.tar.gz -o spectre.tar.gz
echo "55a7517cd3572bd2565df0cf450944a04d5273b279ebb369a895391957f0f960  spectre.tar.gz" | shasum -a 256 -c -
tar -xzf spectre.tar.gz
cd libspectre-0.2.12
export DYLD_FALLBACK_LIBRARY_PATH="$sdk/lib:/usr/lib"
export PKG_CONFIG_PATH="$sdk/lib/pkgconfig:$sdk/share/pkgconfig"
export CPPFLAGS="-I$sdk/include -I$sdk/include/ghostscript"
export LDFLAGS="-L$sdk/lib -Wl,-headerpad_max_install_names"
export CC=clang CFLAGS="-arch arm64 -mmacosx-version-min=15.0"
ls "$sdk/lib/"*libgs* "$sdk/include/ghostscript"
./configure --host=aarch64-apple-darwin --build=x86_64-apple-darwin --prefix="$sdk" --disable-static --disable-dependency-tracking || { tail -120 config.log; exit 1; }
make -j3
make install
