# SPDX-License-Identifier: GPL-2.0-or-later
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Work,
    [int]$Jobs = 12
)
$ErrorActionPreference = 'Stop'
$Work = (Resolve-Path -LiteralPath $Work).Path
$src = (Resolve-Path "$PSScriptRoot\..\..").Path
$sdk = Join-Path $Work 'ucrt64'
$build = Join-Path $Work 'release-build'
$prefix = Join-Path $Work 'release-install'
$toolchain = Split-Path (Get-Command g++.exe).Source
$env:PATH = "$sdk\bin;$sdk\share\qt6\bin;$toolchain;$env:PATH"
$env:CMAKE_PREFIX_PATH = $sdk
$env:PKG_CONFIG_PATH = "$sdk\lib\pkgconfig;$sdk\share\pkgconfig"
$env:QT_PLUGIN_PATH = "$sdk\share\qt6\plugins"
$env:XDG_DATA_DIRS = "$sdk\share"
$opts = @(
    '-S', $src, '-B', $build, '-G', 'Ninja',
    "-DCMAKE_PREFIX_PATH=$sdk", "-DCMAKE_INSTALL_PREFIX=$prefix",
    "-DCMAKE_C_COMPILER=$toolchain\gcc.exe", "-DCMAKE_CXX_COMPILER=$toolchain\g++.exe",
    '-DCMAKE_BUILD_TYPE=Release', '-DCMAKE_CXX_FLAGS_RELEASE=-O2 -DNDEBUG',
    '-DOKULAR_UI=desktop', '-DBUILD_TESTING=OFF', '-DUSE_DBUS=OFF',
    '-DOKULAR_RICH_MARKDOWN=ON', '-DONE_LOOK_STANDALONE=ON',
    '-DFORCE_NOT_REQUIRED_DEPENDENCIES=KF6DocTools;LibSpectre',
    '-DKDE_INSTALL_LIBDIR=lib','-DKDE_INSTALL_QMLDIR=share/qt6/qml',
    '-DKDE_INSTALL_QTPLUGINDIR=share/qt6/plugins',
    '-DKDE_INSTALL_DBUSDIR=share/dbus-1','-DKDE_INSTALL_MANDIR=share/man',
    '-DKDE_INSTALL_APPDIR=share/applications','-DKDE_INSTALL_MIMEDIR=share/mime/packages'
)
& cmake.exe @opts
if ($LASTEXITCODE) { throw 'Configuration failed' }
& cmake.exe --build $build --parallel $Jobs
if ($LASTEXITCODE) { throw 'Compilation failed' }
& cmake.exe --install $build --strip
if ($LASTEXITCODE) { throw 'Installation failed' }
& npm.cmd ci --prefix "$prefix\bin\okular-markdown" --ignore-scripts --prefer-offline --no-audit --no-fund
if ($LASTEXITCODE) { throw 'Markdown dependency installation failed' }
