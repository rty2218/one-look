#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
set -euo pipefail
sdk=$1
build=$2
dest=$3
export PATH="$sdk/bin:$sdk/libexec:$PATH"
export CMAKE_PREFIX_PATH="$sdk"
export PKG_CONFIG_PATH="$sdk/lib/pkgconfig:$sdk/share/pkgconfig"
export DYLD_FALLBACK_LIBRARY_PATH="$sdk/lib:/usr/lib"
export DYLD_FALLBACK_FRAMEWORK_PATH="$sdk/lib:/System/Library/Frameworks"
cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX="$dest" -DCMAKE_PREFIX_PATH="$sdk" \
  -DCMAKE_OSX_ARCHITECTURES="$(uname -m)" -DCMAKE_MACOSX_BUNDLE=ON -DKDE_INSTALL_BUNDLEDIR=bin -DCMAKE_SHARED_LINKER_FLAGS=-Wl,-headerpad_max_install_names -DCMAKE_MODULE_LINKER_FLAGS=-Wl,-headerpad_max_install_names \
  -DOKULAR_UI=desktop -DBUILD_TESTING=OFF -DUSE_DBUS=OFF \
  -DOKULAR_RICH_MARKDOWN=ON -DONE_LOOK_STANDALONE=ON \
  '-DFORCE_NOT_REQUIRED_DEPENDENCIES=KF6DocTools;LibSpectre' \
  -DKDE_INSTALL_QTPLUGINDIR=plugins -DKDE_INSTALL_LIBDIR=lib \
  -DKDE_INSTALL_DATAROOTDIR=share -DKDE_INSTALL_BINDIR=bin
cmake --build "$build" --parallel "$(sysctl -n hw.ncpu)"
cmake --install "$build"
if [[ ! -d "$dest/bin/okular.app" ]]; then
  ditto "$build/bin/okular.app" "$dest/bin/okular.app"
fi
find "$dest" -name '*.app' -o -name '*Generator*' -o -name '*okularpart*'
