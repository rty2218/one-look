# one look

**one look** 是基于 [KDE Okular](https://invent.kde.org/graphics/okular) 的独立开源文档阅读器，主要面向 Windows 桌面用户。

- 在同一窗口打开 PDF、Markdown 和电子书。标签支持拖拽排序、关闭和恢复。
- 支持简体中文界面、中文搜索、目录导航和 PDF 批注。
- 增强 Markdown 后端支持数学公式、代码高亮、Mermaid、Graphviz 和本地图片。可打开[示例文档](generators/markdown/renderer/examples.md)查看效果。

使用 **Ctrl + Tab** 切换文档，**Ctrl + W** 关闭当前标签，**Ctrl + Shift + T** 恢复最近关闭的标签。

## Windows 构建

需要 CMake、支持 C++20 的编译器、Qt 6、KDE Frameworks 6、Poppler Qt6 和 Discount 等开发库。以下命令假设已配置好对应 SDK。增强 Markdown 功能另需 Node.js 和本地 Edge 或 Chrome。

```powershell
git clone https://github.com/rty2218/one-look.git
cd one-look
cmake -S . -B build -G Ninja -DOKULAR_UI=desktop -DOKULAR_RICH_MARKDOWN=ON -DUSE_DBUS=OFF -DCMAKE_INSTALL_PREFIX="$PWD/install"
cmake --build build --parallel
cmake --install build
npm ci --prefix install/bin/okular-markdown --ignore-scripts --no-audit --no-fund
.\install\bin\one-look.exe
```

在 SDK 环境中运行，确保 Qt 和 KDE 的动态库及插件可被找到。Windows 可执行文件名为 `one-look.exe`。项目沿用上游的 CMake 目标名、插件接口和部分配置标识。

## 来源与许可

本项目基于 KDE Okular 源码快照 [b3f288df5](https://github.com/KDE/okular/commit/b3f288df57ce25062eb2bba9c05260be5f5e969f)，由社区独立维护。感谢 KDE 和 Okular 的所有贡献者。项目保留上游版权声明和各文件的 SPDX 标识，许可证全文见 [LICENSES](LICENSES/)。第三方依赖遵循各自的许可证。

欢迎通过 [GitHub Issues](https://github.com/rty2218/one-look/issues) 报告问题，或提交 Pull Request。

## Build instructions

Okular can be built like many other applications developed by KDE.
See https://community.kde.org/Get_Involved/development for an introduction.

If your build environment is set up correctly, you can also build Okular using CMake:

```bash
git clone https://github.com/rty2218/one-look.git
cd one-look
mkdir build
cd build
cmake -DCMAKE_INSTALL_PREFIX=/path/to/your/install/dir ..
make
make install
```

Okular also builds tests in the build tree. To run them, you have to run `make install` first.

If you install Okular in a different path than your system install directory it is possible that you need to run

```bash
source prefix.sh
```

so that the correct Okular instance and libraries are picked up.
Afterwards one can run `okular` inside the shell instance.
The source command is also required to run the tests manually.

As stated above, Okular has various build targets.
Two of them are executables.
You can choose which executable to build by passing a flag to CMake:

```bash
cmake -DCMAKE_INSTALL_PREFIX=/path/to/your/install/dir -DOKULAR_UI=desktop ..
```
Available options are `desktop`, `mobile`, and `both`.

### Rich Markdown rendering

On desktop builds with Discount and Poppler Qt6, configure with
`-DOKULAR_RICH_MARKDOWN=ON` to build an additional, higher-priority renderer.
It requires Node.js 22.16 or newer and a local installation of Edge, Chrome or
Chromium. After installing Okular, run the following from the install prefix
to install the pinned dependencies alongside the renderer.

```sh
npm ci --prefix bin/okular-markdown --ignore-scripts --no-audit --no-fund
```

Open [the example document](generators/markdown/renderer/examples.md) in Okular.
The renderer uses an isolated headless browser to paginate the document in
memory. Poppler draws the resulting pages and provides the text layer, outline
and links. PDF export preserves vector graphics. Formulas are drawn as SVG,
so plain-text search and export do not reproduce their TeX source.

Supported extensions include inline and display TeX, AMS environments, chemical
notation, marked text, syntax highlighting, footnotes, task lists, tables,
`[TOC]`, Mermaid, Graphviz (`dot`), and legacy `flow` and `sequence` fences.
The print layout is A4. Large diagrams are scaled to fit a page. Document
scripts and network resources are disabled. Use relative image paths inside
the document directory or its subdirectories. Unsupported formulas and
diagrams fall back to source text. If the renderer is unavailable, canceled
or exceeds two minutes, Okular retries with its basic Markdown backend.

For renderer tests, run `npm ci --ignore-scripts` and `npm test` in
`generators/markdown/renderer`. The native `richmarkdowntest` runs through
CTest after installation and checks opening, pagination, navigation, export
and printing without overwriting the source.

### Simplified Chinese on Windows

When installing the desktop app outside the KDE SDK prefix, CMake also installs
the Simplified Chinese translations for shared KDE menus and actions. If the SDK
uses a custom layout, pass `-DOKULAR_KF_LOCALE_DIR=C:/path/to/locale` pointing to
the directory containing `zh_CN/LC_MESSAGES/kxmlgui6.mo`. Install the matching Qt
translations package for standard Qt controls.

If the UI stays in English on a Chinese Windows desktop, check whether the
launching shell sets `LC_ALL`, `LC_MESSAGES`, or `LANG` to `C` or `C.UTF-8`.
Unset those overrides for the application process to follow the Windows language.

### clang-format

The Okular project uses clang-format to enforce source code formatting.
See [README.clang_format](https://invent.kde.org/graphics/okular/-/blob/master/README.clang-format) for more information.
