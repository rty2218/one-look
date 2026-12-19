# one look on macOS

## Install

Download the artifact for your Mac from the [macOS workflow](https://github.com/rty2218/one-look/actions/workflows/macos.yml). The arm64 image is for Apple Silicon. The x86_64 image is for Intel. Extract the ZIP, then run `shasum -a 256 -c one-look-macOS-arm64.dmg.sha256` or the equivalent x86_64 command in the extracted folder. Open the DMG and drag **one look** to Applications.

These builds use ad hoc signatures for local testing. They are not Developer ID signed or notarized. macOS may block downloaded builds. Do not disable Gatekeeper. A public distribution build needs a Developer ID identity, signed nested components and notarization.

## Build

Use a native Mac with Xcode command-line tools, Git, CMake, Ninja, pkg-config, Python 3.10+, Node.js 24 with npm and 7-Zip (`7z` or `7zz`). The GitHub workflow runs on the macOS 26 arm64 and macOS 15 Intel images, targeting macOS 15 or later. A local build uses the current CPU architecture. Run `./script/build_and_run.sh --verify` from the repository root to build, test, package and launch. Output goes under `build-macos-<arch>`.

The SDK lock files list the package paths and SHA-256 checksums from the KDE Craft Qt 6 26.12 binary repository for each architecture. The SDK download cache lives under `~/Library/Caches/one-look`. The external engine images have a separate cache. On version changes, refresh both platform locks together and check the library paths and corresponding license files.

1. `sdk.py` downloads and checks each archive. `spectre.sh` builds the PostScript renderer with the SDK's Ghostscript.
2. `build.sh` builds a C++20/Qt 6 desktop application with the Office and enhanced Markdown generators, including standalone checks for both.
3. `bundle.py` copies the application, generators, translations and support files. It follows Mach-O dependencies and changes the executables' library search paths to use the app's Frameworks directory.
4. `engines.sh` adds native LibreOffice, Chromium, Node.js and the npm dependencies from the lockfile. Office font overrides use temporary directories outside the application bundle.
5. `package.sh` runs the bundled checks with the SDK paths removed, verifies code signatures, launches the GUI and creates and verifies a compressed disk image.

The GitHub workflow uses read-only repository permissions. A successful job uploads the DMG and SHA-256 file as a GitHub Actions artifact for 30 days. No GitHub Release is published automatically.
