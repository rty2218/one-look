# Windows x64 离线安装包

目标环境为 Windows 10 1903 及以上版本或 Windows 11 的 x64 系统。程序清单启用 UTF-8，确保包含中文的用户目录可用。

使用 PowerShell 7、Python 3.11+、Git、CMake 3.22+、Ninja、UCRT64 GCC 和 Node.js 24.14.1 构建。应用与运行库使用同一架构。以下步骤从源码仓库根目录执行。把构建依赖放在仓库外的工作目录中，示例使用 `../win-env`。

## 依赖

- `ucrt64` 放置 Qt 6、KDE Frameworks 6 和生成器开发库，包含 Poppler Qt6、libzip、SQLite、Ghostscript、LibSpectre、Discount、DjVu 和 EPUB 等。安装包的 `licenses/sdk-packages.json` 列出了此次 SDK 的包名和校验值，重新打包前将对应清单放到工作目录下的 `packages.json`。
- `one-look/LibreOffice` 使用 [LibreOffice 26.8.3 x64](https://download.documentfoundation.org/libreoffice/stable/26.8.3/win/x86_64/) 官方 MSI 的管理映像。使用 `msiexec /a <MSI完整路径> /qn TARGETDIR=<映像完整路径>` 解压到空目录。原包 SHA-256 为 `0e6918c273eabbdbbd800ee0dacbbf130a14c13c2e4cec861b06dd59e015bf94`。只使用未添加个人扩展或配置的映像。
- `pack-tools/nsis` 解压 [MSYS2 UCRT64 NSIS](https://packages.msys2.org/packages/mingw-w64-ucrt-x86_64-nsis) 3.13-2，包含 `ucrt64/bin/makensis.exe`。包的 SHA-256 为 `262c2453ee69924e4995a6f3c685edb96e57e57e749d38f8f89732be6ffccff7`。
- `pack-tools/chromium.zip` 使用 [ungoogled-chromium Windows x64 159.0.8154.58-1.1](https://github.com/ungoogled-software/ungoogled-chromium-windows/releases/tag/159.0.8154.58-1.1) 的 windows_x64.zip。脚本校验 SHA-256 并从浏览器读取第三方声明。
- 把 [Node.js 许可](https://raw.githubusercontent.com/nodejs/node/v24.14.1/LICENSE) 和 [Chromium 许可](https://raw.githubusercontent.com/chromium/chromium/main/LICENSE) 分别保存为 `pack-tools/Node-LICENSE.txt` 和 `pack-tools/Chromium-LICENSE.txt`。

## 构建与验证

```powershell
pwsh -NoProfile -File packaging/windows/build-release.ps1 -Work ../win-env
py packaging/windows/stage.py ../win-env ../win-env/package-x64
py packaging/windows/package.py ../win-env ../win-env/package-x64 ../dist
```

使用干净的源码提交和新的暂存目录。脚本将 Git HEAD 对应源码、许可证、构建输入清单、界面翻译、字体引擎、Office 和 Markdown 渲染组件打进安装包。构建中的版本可用 `--tree` 指定对应 Git 树。输出包含安装程序及其 SHA-256 校验文件。发布新版本时重新核对各运行库、安全更新和分发所需的源码与许可材料。

安装包默认安装到当前用户的 Programs 目录。安装和卸载均支持 `/S` 静默模式。选择「打开方式」只注册候选应用。卸载只删除打包时列出的文件及本程序创建的快捷方式和注册表项，用户文档、设置和缓存予以保留。

分发前在无 SDK 路径的环境中运行安装程序，核对文件清单、主程序启动、中文路径、PDF、Office 六种格式、交互放映、Markdown 公式和图表以及卸载。打包脚本不签名，也不会自动上传。
