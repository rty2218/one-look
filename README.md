# one look

**one look** 是基于 [KDE Okular](https://invent.kde.org/graphics/okular) 的独立开源文档阅读器，主要面向 Windows 桌面用户。

- 在同一窗口打开 PDF、Markdown 和电子书。标签支持拖拽排序、关闭和恢复。
- 支持 [Office 文档](#office-文档)（DOC、DOCX、PPT、PPTX、XLS、XLSX），可搜索、复制、打印和导出 PDF。
- 支持简体中文界面、中文搜索、目录导航和 PDF 批注。
- 增强 Markdown 后端支持数学公式、代码高亮、Mermaid、Graphviz 和本地图片。可打开[示例文档](generators/markdown/renderer/examples.md)查看效果。

使用 **Ctrl + Tab** 切换文档，**Ctrl + W** 关闭当前标签，**Ctrl + Shift + T** 恢复最近关闭的标签。

## Office 文档

在 one look 中直接打开文件即可分页阅读。工具栏和「视图」菜单会根据文件类型显示相应操作，也可以按 **Shift + F5** 在独立的 LibreOffice 窗口中查看交互内容。

| 格式 | 标签页预览 | Shift + F5 |
| --- | --- | --- |
| DOC、DOCX | 正文、表格、插图、数学公式和标题目录 | 在 Writer 中查看只读副本 |
| PPT、PPTX | 每张幻灯片一页，包含隐藏页 | 使用 Impress 从当前页放映，按空格或方向键推进动画，Esc 退出 |
| XLS、XLSX | 按工作簿的打印设置显示公式结果、图表和图片，使用目录切换工作表 | 在 Calc 中只读查看单元格、公式栏和打印区域以外的内容 |

标签页和导出的 PDF 均为静态页面。分享 PDF 前请检查隐藏幻灯片。表格预览遵循打印范围，隐藏的工作表默认不导出。字体缺失、特殊公式、嵌入对象、媒体编码和 PowerPoint 专有动画可能造成显示差异。受密码保护的文件暂不支持直接预览。

桌面版构建使用 Poppler Qt6、Qt Concurrent、Qt Network 和 SQLite 3.25 以上版本。建议安装 libzip 开发包，启用新版 Office 文件的字体检测和兼容处理。运行时使用本机的 [LibreOffice](https://www.libreoffice.org/download/)（含 Writer、Impress、Calc 和 Math）。Windows 可使用标准安装，也可以将完整运行目录放在安装前缀下，使 `LibreOffice/program/soffice.exe` 与 `bin/one-look.exe` 位于同一前缀。自定义路径可通过环境变量 `ONE_LOOK_SOFFICE` 指定可执行文件的绝对路径。

### 字体补全

在 Windows 上使用随应用部署且目录可写的 LibreOffice 时，阅读器优先使用系统字体、Office 已缓存的云字体和应用自带字体。检测到缺字时，先显示可用的替代字体，再在后台下载并校验所需的字形和许可文件。**下载完成后标签页会自动更新，保留阅读位置和缩放，无需按 F5。** 正在使用对话框或文档有未保存的修改时，更新会暂缓。重新排版失败时保留已有预览。已单独打开的 LibreOffice 交互窗口不参与自动更新。

当前索引含 2,107 个字体家族，来源包括 [Google Fonts](https://github.com/google/fonts)、Adobe [思源黑体](https://github.com/adobe-fonts/source-han-sans)和[思源宋体](https://github.com/adobe-fonts/source-han-serif)、[Noto CJK](https://github.com/notofonts/noto-cjk) 和[霞鹜文楷](https://github.com/lxgw/LxgwWenKai)。阅读器按文档需求选择常规、粗体、斜体或相应的变体。字体仅供应用临时加载，不安装到 Windows。

无法获取原字体时，会参考文档声明的备用字体、字形分类（PANOSE）、字宽、衬线、等宽属性和字体名称选择本机字体。例如仿宋_GB2312 缺失时优先使用仿宋。特殊符号、数学和图标字体交由渲染引擎处理。商业字体、字库以外的字体、旧版二进制文件的特殊记录及超大文档中未扫描到的字形仍可能出现替换、换行和分页差异。

下载只使用内置索引指定的 GitHub 文件地址及 jsDelivr 备用地址，服务方可看到请求的字体资源。阅读器不会上传文档，也不会使用文档提供的网址下载字体。字体和许可文件按长度与 Git 对象 ID 校验后保存在 `%LOCALAPPDATA%\one-look\office-fonts`。设置 `ONE_LOOK_OFFLINE=1` 可关闭网络下载。为限制异常文档带来的流量，每份文档最多识别 128 个字体名称，每次打开最多安排 192 MiB 的下载，同时最多传输三个文件。

### 大文件与缓存

预览使用临时副本和独立的 LibreOffice 配置，禁用宏执行和 OLE 自动化。文件复制、字体检测、转换和分页在后台执行，可通过进度窗口取消。Windows 下会根据可用内存限制转换进程的内存占用。单次转换上限为 5 分钟、输出 1 GiB、50,000 页。超出限制时停止预览，原文件保持不变。

阅读器在当前用户的应用缓存目录下使用 `office/previews.sqlite` 保存未加密的 PDF 预览。再次打开时按文件内容、渲染器和字体环境校验，命中后跳过转换。缓存不可用时会直接转换。单份预览超过 256 MiB 时不缓存。写入时淘汰超过 14 天未使用的预览，并将有效预览总量控制在 512 MiB 以内。SQLite 文件可能保留已释放的空间。处理敏感文档前可设置 `ONE_LOOK_NO_CACHE=1` 禁用预览缓存。关闭应用后可以删除该数据库以清空缓存。

安装后在 SDK 环境中运行 `ctest --test-dir build -R "^officetest$" --output-on-failure` 可验证六种格式、字体识别、取消和缓存。未找到 LibreOffice 时会跳过需要实际渲染的用例。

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
