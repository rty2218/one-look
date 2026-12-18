; SPDX-License-Identifier: GPL-2.0-or-later
Unicode true
RequestExecutionLevel user
ManifestDPIAware true
SetCompressor zlib
SetDatablockOptimize off
SetCompress force
!include "MUI2.nsh"
!include "LogicLib.nsh"
!include "WinVer.nsh"

!define PRODUCT "one look"
!define APPKEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\OneLookReader"
!define OPENKEY "Software\Classes\Applications\one-look.exe"
!define MUI_ICON "${ICONFILE}"
!define MUI_UNICON "${ICONFILE}"
Name "${PRODUCT} ${VERSION}"
OutFile "${OUTPUT}"
InstallDir "$LOCALAPPDATA\Programs\one look"
InstallDirRegKey HKCU "${APPKEY}" "InstallLocation"
VIProductVersion "${FILEVERSION}"
VIAddVersionKey /LANG=1033 "ProductName" "one look"
VIAddVersionKey /LANG=1033 "FileDescription" "one look • Windows x64 Setup"
VIAddVersionKey /LANG=1033 "FileVersion" "${VERSION}"
VIAddVersionKey /LANG=1033 "ProductVersion" "${VERSION}"
VIAddVersionKey /LANG=1033 "LegalCopyright" "one look and KDE Okular contributors"
ShowInstDetails nevershow
ShowUninstDetails nevershow
BrandingText "one look  /  Windows x64"

!define MUI_ABORTWARNING
!define MUI_COMPONENTSPAGE_NODESC
!define MUI_WELCOMEPAGE_TEXT "$(Intro)"
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_RUN "$INSTDIR\bin\one-look.exe"
!define MUI_FINISHPAGE_RUN_TEXT "$(Launch)"
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_UNPAGE_FINISH
!insertmacro MUI_LANGUAGE "SimpChinese"
!insertmacro MUI_LANGUAGE "English"

LangString Intro ${LANG_SIMPCHINESE} "安装后可以直接阅读 PDF、Office、Markdown 和电子书。$\r$\n$\r$\n安装包已包含排版和预览组件，无需另装 Office 或浏览器。首次补全缺少的字体时需要联网。$\r$\n$\r$\n仅为当前用户安装，不改变现有默认应用。"
LangString Intro ${LANG_ENGLISH} "Read PDF, Office, Markdown and e-books. The required rendering engines are included. Optional font downloads require a connection.$\r$\n$\r$\nSetup installs for the current user and leaves your default apps unchanged."
LangString Launch ${LANG_SIMPCHINESE} "启动 one look"
LangString Launch ${LANG_ENGLISH} "Launch one look"
LangString Reader ${LANG_SIMPCHINESE} "阅读器和离线预览组件（必选）"
LangString Reader ${LANG_ENGLISH} "Reader and offline rendering engines (required)"
LangString Desktop ${LANG_SIMPCHINESE} "创建桌面快捷方式"
LangString Desktop ${LANG_ENGLISH} "Create a desktop shortcut"
LangString OpenWith ${LANG_SIMPCHINESE} "添加到 Windows「打开方式」"
LangString OpenWith ${LANG_ENGLISH} "Add to Windows Open With"
LangString FolderError ${LANG_SIMPCHINESE} "请选择空目录，或选择之前安装 one look 的目录。"
LangString FolderError ${LANG_ENGLISH} "Choose an empty directory or an existing one look installation."
LangString CloseApp ${LANG_SIMPCHINESE} "请关闭 one look 及其打开的放映和交互查看窗口，然后重试。"
LangString CloseApp ${LANG_ENGLISH} "Close one look and its interactive viewers before continuing."

Function .onInit
  SetRegView 64
  SetShellVarContext current
  ReadRegStr $0 HKLM "SOFTWARE\Microsoft\Windows NT\CurrentVersion" "CurrentBuildNumber"
  ${IfNot} ${AtLeastWin10}
  ${OrIf} $0 < 18362
    MessageBox MB_ICONSTOP|MB_OK "Windows 10 (1903+) / Windows 11 x64 required." /SD IDOK
    Abort
  ${EndIf}
FunctionEnd

Function un.onInit
  SetRegView 64
  SetShellVarContext current
FunctionEnd

!macro CheckClosed
  retry:
  ClearErrors
  FileOpen $0 "$INSTDIR\bin\one-look.exe" a
  IfErrors busy
  FileClose $0
  Goto done
  busy:
  MessageBox MB_ICONEXCLAMATION|MB_RETRYCANCEL "$(CloseApp)" /SD IDCANCEL IDRETRY retry
  Abort
  done:
!macroend

Section "$(Reader)" Main
  SectionIn RO
  IfFileExists "$INSTDIR\*.*" 0 clean
  ReadRegStr $0 HKCU "${APPKEY}" "InstallLocation"
  StrCmp "$0" "$INSTDIR" 0 unknown
  IfFileExists "$INSTDIR\Uninstall.exe" 0 unknown
  IfFileExists "$INSTDIR\bin\one-look.exe" upgrade unknown
  unknown:
    MessageBox MB_OK|MB_ICONSTOP "$(FolderError)" /SD IDOK
    Abort
  upgrade:
    !insertmacro CheckClosed
  clean:
  SetOutPath "$INSTDIR"
  SetOverwrite on
  File /r "${STAGE}\*"
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  WriteRegStr HKCU "${APPKEY}" "DisplayName" "one look"
  WriteRegStr HKCU "${APPKEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${APPKEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${APPKEY}" "DisplayIcon" "$INSTDIR\bin\one-look.exe,0"
  WriteRegStr HKCU "${APPKEY}" "UninstallString" '$\"$INSTDIR\Uninstall.exe$\"'
  WriteRegStr HKCU "${APPKEY}" "QuietUninstallString" '$\"$INSTDIR\Uninstall.exe$\" /S'
  WriteRegDWORD HKCU "${APPKEY}" "NoModify" 1
  WriteRegDWORD HKCU "${APPKEY}" "NoRepair" 1
  WriteRegDWORD HKCU "${APPKEY}" "EstimatedSize" ${KIB}
  SetOutPath "$INSTDIR\bin"
  CreateShortcut "$SMPROGRAMS\one look.lnk" "$INSTDIR\bin\one-look.exe"
SectionEnd

Section "$(Desktop)" DesktopLink
  CreateShortcut "$DESKTOP\one look.lnk" "$INSTDIR\bin\one-look.exe"
  WriteRegDWORD HKCU "${APPKEY}" "DesktopLink" 1
SectionEnd

Section "$(OpenWith)" OpenWith
  WriteRegStr HKCU "${OPENKEY}" "FriendlyAppName" "one look"
  WriteRegStr HKCU "${OPENKEY}\shell\open\command" "" '$\"$INSTDIR\bin\one-look.exe$\" $\"%1$\"'
  !include "${TYPES}"
SectionEnd

Section "Uninstall"
  IfFileExists "$INSTDIR\bin\one-look.exe" 0 clean
  !insertmacro CheckClosed
  clean:
  ReadRegStr $0 HKCU "${APPKEY}" "InstallLocation"
  ${If} $0 == "$INSTDIR"
    Delete "$SMPROGRAMS\one look.lnk"
    ReadRegDWORD $1 HKCU "${APPKEY}" "DesktopLink"
    ${If} $1 == 1
      Delete "$DESKTOP\one look.lnk"
    ${EndIf}
    ReadRegStr $0 HKCU "${OPENKEY}\shell\open\command" ""
    ${If} $0 == '$\"$INSTDIR\bin\one-look.exe$\" $\"%1$\"'
      DeleteRegKey HKCU "${OPENKEY}"
    ${EndIf}
    DeleteRegKey HKCU "${APPKEY}"
  ${EndIf}
  ; Generated from the exact payload. Never recursively delete user files.
  !include "${REMOVE}"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir "$INSTDIR"
SectionEnd
