; FaceLink 0.7 Windows 安装包（NSIS 3 + MUI2，Unicode）
; 用法：makensis.exe installer\FaceLink.nsi
; 产物：dist\FaceLink-0.7-Setup.exe

Unicode true
SetCompressor /SOLID lzma
!include "MUI2.nsh"
!include "x64.nsh"

!define APPNAME "FaceLink 人脸解锁"
!define APPVER "0.7"
!define UNINST_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\FaceLink"

Name "${APPNAME} ${APPVER}"
OutFile "..\dist\FaceLink-0.7-Setup.exe"
InstallDir "$PROGRAMFILES64\FaceLink"
InstallDirRegKey HKLM "Software\FaceLinkDeploy" "InstallDir"
RequestExecutionLevel admin
BrandingText "FaceLink 0.7 · 无人脸活体检测，仅限实验环境"
ShowInstDetails show
ShowUninstDetails show

VIProductVersion "0.7.0.0"
VIAddVersionKey "ProductName" "FaceLink"
VIAddVersionKey "FileDescription" "FaceLink Windows 人脸解锁安装程序"
VIAddVersionKey "FileVersion" "0.7"
VIAddVersionKey "ProductVersion" "0.7"
VIAddVersionKey "LegalCopyright" "FaceLink Lab"

Var AutoStartArg

!define MUI_ABORTWARNING
!define MUI_WELCOMEPAGE_TITLE "安装 ${APPNAME} ${APPVER}"
!define MUI_WELCOMEPAGE_TEXT "本向导将在这台电脑上安装 FaceLink 的 Windows 锁屏解锁组件：$\r$\n$\r$\n  - 锁屏凭据提供程序（Credential Provider）$\r$\n  - 托盘监听器与手机配对工具$\r$\n  - 自动注册计划任务，并保护原有 PIN 仍为默认登录方式$\r$\n$\r$\n安装过程中会弹出一个 PowerShell 窗口，需要在该窗口内输入两遍当前账户的 Windows 登录密码（微软账户密码，不是 PIN），用于本机 DPAPI 加密保存以完成自动解锁。$\r$\n$\r$\n警告：FaceLink 0.7 没有人脸活体检测，照片或视频也可能通过比对并解锁本机，仅建议用于实验环境。$\r$\n$\r$\n前提：本机为 64 位 Windows 10/11，且手机已与电脑完成蓝牙配对。"
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_TITLE "FaceLink 安装完成"
!define MUI_FINISHPAGE_TEXT "若刚才的 PowerShell 窗口仍然开着，请先确认窗口中显示“安装完成。”，再关闭该窗口。$\r$\n$\r$\n使用步骤：$\r$\n  1. 确认托盘里 FaceLinkWatch 正在运行并已连接手机蓝牙；$\r$\n  2. 按 Win+L 锁屏，等 5 秒后移动鼠标或按一个键；$\r$\n  3. 手机完成人脸识别后电脑自动解锁；不触发人脸时照常输入 PIN。$\r$\n$\r$\n此源码版未内置设备证书。先运行“重新绑定手机”配对，再以管理员身份运行$\r$\n  powershell -ExecutionPolicy Bypass -File $\"$INSTDIR\setup\install.ps1$\" -Resume$\r$\n即可刷新设备公钥。"
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "SimpChinese"

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_OK|MB_ICONSTOP "FaceLink 仅支持 64 位 Windows 10/11。"
    Abort
  ${EndIf}
  StrCpy $AutoStartArg ""
FunctionEnd

Function un.onInit
  MessageBox MB_YESNO|MB_ICONQUESTION "确定要卸载 ${APPNAME} 吗？$\r$\n$\r$\n将移除锁屏凭据提供程序、保存的密码、计划任务、自启配置和程序文件。$\r$\n原有的 PIN / 密码登录方式不受影响。" IDYES +2
  Abort
FunctionEnd

Section "1. FaceLink 锁屏解锁组件（必需）" SecCore
  SectionIn RO
  SetOutPath "$INSTDIR"
  SetOverwrite on
  File "..\FaceLink.exe"
  File "..\FaceLinkPair.exe"
  File "..\FaceLinkWatch.exe"
  File "..\Start.cmd"
  File "..\README.md"
  File /oname=使用说明.txt "..\README.md"
  SetOutPath "$INSTDIR\CredentialProvider"
  File "..\CredentialProvider\FaceLinkCP.dll"
  SetOutPath "$INSTDIR\setup"
  File "..\setup\install.ps1"
  SetOutPath "$INSTDIR\LoginLab"
  SetOutPath "$INSTDIR"

  ; 标准用户需要写 watch.log，并能在重新绑定手机时更新 LoginLab\device.cer
  DetailPrint "设置目录权限（允许标准用户写入日志与重新绑定手机）..."
  nsExec::ExecToLog 'icacls "$INSTDIR" /grant *S-1-5-32-545:(OI)(CI)M /T /Q'

  WriteUninstaller "$INSTDIR\uninstall.exe"
  CreateDirectory "$SMPROGRAMS\FaceLink"
  CreateShortCut "$SMPROGRAMS\FaceLink\重新绑定手机.lnk" "$INSTDIR\FaceLinkPair.exe"
  CreateShortCut "$SMPROGRAMS\FaceLink\FaceLink 使用说明.lnk" "$INSTDIR\使用说明.txt"
  CreateShortCut "$SMPROGRAMS\FaceLink\卸载 FaceLink.lnk" "$INSTDIR\uninstall.exe"

  WriteRegStr HKLM "Software\FaceLinkDeploy" "InstallDir" "$INSTDIR"
  WriteRegStr HKLM "${UNINST_KEY}" "DisplayName" "${APPNAME} ${APPVER}"
  WriteRegStr HKLM "${UNINST_KEY}" "DisplayVersion" "${APPVER}"
  WriteRegStr HKLM "${UNINST_KEY}" "Publisher" "FaceLink Lab"
  WriteRegStr HKLM "${UNINST_KEY}" "DisplayIcon" "$INSTDIR\FaceLinkWatch.exe"
  WriteRegStr HKLM "${UNINST_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKLM "${UNINST_KEY}" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegDWORD HKLM "${UNINST_KEY}" "NoModify" 1
  WriteRegDWORD HKLM "${UNINST_KEY}" "NoRepair" 1

  StrCpy $AutoStartArg ""
  ; SecCore 之后声明的第 2 个 Section（SecAuto）的索引为 1
  SectionGetFlags 1 $0
  IntOp $1 $0 & 1
  StrCmp $1 0 +2
    StrCpy $AutoStartArg "-AutoStartWatcher"

  DetailPrint "运行安装脚本（会弹出 PowerShell 窗口，请输入 Windows 登录密码）..."
  IfSilent skip_install_script
  ClearErrors
  ; 安装包本身是 32 位进程，必须用 Sysnative 启动 64 位 PowerShell，
  ; 否则注册表写入会被重定向到 WOW6432Node，凭据提供程序无法生效。
  ExecWait '"$WINDIR\Sysnative\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy Bypass -NoExit -File "$INSTDIR\setup\install.ps1" $AutoStartArg'
  IfErrors 0 +3
    MessageBox MB_OK|MB_ICONSTOP "无法启动 PowerShell 安装脚本。请手动以管理员身份运行：$\r$\n$\r$\npowershell -ExecutionPolicy Bypass -File $\"$INSTDIR\setup\install.ps1$\" $AutoStartArg"
    Abort
  IfFileExists "$WINDIR\System32\FaceLinkCP.dll" +2 0
    MessageBox MB_OK|MB_ICONEXCLAMATION "尚未检测到 C:\Windows\System32\FaceLinkCP.dll。可能是密码输入被取消或脚本出错，请重新运行安装包，或手动执行 setup\install.ps1。"
  Goto end_install_script
skip_install_script:
  DetailPrint "静默模式：仅解压程序文件，跳过需交互输入密码的组件安装脚本。"
end_install_script:
SectionEnd

Section "2. 开机自动启动托盘监听器（推荐）" SecAuto
  ; 仅作勾选项；实际由 SecCore 读取勾选状态后传递 -AutoStartWatcher 给 install.ps1
SectionEnd

!insertmacro MUI_FUNCTION_DESCRIPTION_BEGIN
  !insertmacro MUI_DESCRIPTION_TEXT ${SecCore} "安装程序文件并注册 Windows 锁屏凭据提供程序。安装时会弹出 PowerShell 窗口要求输入 Windows 登录密码（不是 PIN）。"
  !insertmacro MUI_DESCRIPTION_TEXT ${SecAuto} "登录 Windows 后自动在托盘启动 FaceLinkWatch，并立即启动一次；不勾选则每次登录后需手动运行 FaceLinkWatch.exe。"
!insertmacro MUI_FUNCTION_DESCRIPTION_END

Section "Uninstall"
  DetailPrint "移除 FaceLink 解锁组件（凭据提供程序、保存的密码、计划任务）..."
  nsExec::ExecToLog '"$WINDIR\Sysnative\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy Bypass -File "$INSTDIR\setup\install.ps1" -Uninstall'
  Delete "$SMPROGRAMS\FaceLink\*.lnk"
  RMDir "$SMPROGRAMS\FaceLink"
  RMDir /r "$INSTDIR"
  DeleteRegKey HKLM "Software\FaceLinkDeploy"
  DeleteRegKey HKLM "${UNINST_KEY}"
SectionEnd
