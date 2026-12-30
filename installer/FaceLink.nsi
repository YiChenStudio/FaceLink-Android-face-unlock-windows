; FaceLink 0.7 Windows 安装包（NSIS 3 + MUI2，Unicode）
; 用法：makensis.exe installer\FaceLink.nsi
; 产物：dist\FaceLink-0.7.10-Windows-x64-Setup.exe

Unicode true
SetCompressor /SOLID lzma
!include "MUI2.nsh"
!include "x64.nsh"

!define APPNAME "FaceLink 人脸解锁"
!define APPVER "0.7.10"
!define UNINST_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\FaceLink07"

Name "${APPNAME} ${APPVER}"
OutFile "..\dist\FaceLink-0.7.10-Windows-x64-Setup.exe"
InstallDir "$PROGRAMFILES64\FaceLink07"
RequestExecutionLevel admin
BrandingText "FaceLink 0.7 · 无人脸活体检测，仅限实验环境"
ShowInstDetails show
ShowUninstDetails show

VIProductVersion "0.7.10.0"
VIAddVersionKey "ProductName" "FaceLink"
VIAddVersionKey "FileDescription" "FaceLink Windows 人脸解锁安装程序"
VIAddVersionKey "FileVersion" "0.7.10"
VIAddVersionKey "ProductVersion" "0.7.10"
VIAddVersionKey "LegalCopyright" "FaceLink Lab"

Var AutoStartArg
Var BootArg

!define MUI_ABORTWARNING
!define MUI_WELCOMEPAGE_TITLE "安装 ${APPNAME} ${APPVER}"
!define MUI_WELCOMEPAGE_TEXT "仅供隔离测试环境使用。此版本没有活体检测，照片或视频可能解锁电脑。请保留可用的 PIN 或密码登录方式。$\r$\n$\r$\n请先配对手机，在安卓端选择电脑、录入人脸，并把导出的公开证书复制到电脑。$\r$\n$\r$\n安装时需核对手机指纹，填写手机蓝牙地址，手动输入当前 Windows 账户和密码。密码由本机 DPAPI 加密保存，供人脸匹配后自动提交。安装将注册 Windows 登录组件，可选登录后启动监听器，也可单独选择开机和注销后登录服务。该服务常驻，开机时自动识别，注销后等待键鼠操作再识别，每组最多 3 轮，失败后可反复手动触发。$\r$\n$\r$\n继续表示同意上述更改。请勿使用其他管理员账户代为安装。"
!insertmacro MUI_PAGE_WELCOME

!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_TITLE "FaceLink 安装完成"
!define MUI_FINISHPAGE_TEXT "请在手机上启动蓝牙服务。确认桌面托盘的 FaceLink 监听器已连接。若没有启用自启动，请从开始菜单运行监听器。$\r$\n$\r$\n锁屏 5 秒后移动鼠标。比对失败时等待 3 秒，再移动鼠标即可重试，次数不限。$\r$\n$\r$\n如无法识别，请使用原 PIN 或密码。可从 Windows 已安装的应用中卸载。"
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "SimpChinese"

Function .onInit
  IfSilent 0 +2
    Abort
  SetRegView 64
  SetShellVarContext all
  StrCpy $INSTDIR "$PROGRAMFILES64\FaceLink07"
  ReadRegStr $0 HKLM "Software\FaceLinkDeploy07" "InstallDir"
  StrCmp $0 "$INSTDIR" 0 checkFiles
  ReadRegStr $1 HKLM "${UNINST_KEY}" "DisplayVersion"
  StrCmp $1 "${APPVER}" existing07 conflict
checkFiles:
  IfFileExists "$WINDIR\Sysnative\FaceLinkCP.dll" conflict
  IfFileExists "$INSTDIR\*.*" conflict existing07
conflict:
  MessageBox MB_ICONSTOP "检测到其他 FaceLink 版本或已有目标目录。升级前，请先卸载旧版 Windows 组件并重启，避免覆盖正在运行的服务。"
  Abort
existing07:
  ${IfNot} ${RunningX64}
    MessageBox MB_OK|MB_ICONSTOP "FaceLink 仅支持 64 位 Windows 10/11。"
    Abort
  ${EndIf}
  StrCpy $AutoStartArg ""
FunctionEnd

Function un.onInit
  SetRegView 64
  SetShellVarContext all
  StrCpy $INSTDIR "$PROGRAMFILES64\FaceLink07"
  MessageBox MB_YESNO|MB_ICONQUESTION "确定要卸载 ${APPNAME} 吗？$\r$\n$\r$\n将移除开机和注销后登录服务、锁屏凭据提供程序、保存的密码、计划任务、自启配置和程序文件。$\r$\n原有的 PIN / 密码登录方式不受影响。" IDYES +2
  Abort
FunctionEnd

Section "1. FaceLink 锁屏解锁组件（必需）" SecCore
  SectionIn RO
  StrCpy $INSTDIR "$PROGRAMFILES64\FaceLink07"
  SetOutPath "$INSTDIR"
  SetOverwrite on
  File "..\FaceLink.exe"
  File "..\FaceLinkPair.exe"
  File "..\FaceLinkWatch.exe"
  ; Same-version re-pairing can run while the installed service is idle.
  SetOverwrite off
  File "..\BootLogin\FaceLinkBoot.exe"
  SetOverwrite on
  File "..\Start.cmd"
  File "..\README.md"
  File /oname=使用说明.txt "..\README.zh-CN.md"
  SetOutPath "$INSTDIR\CredentialProvider"
  File "..\CredentialProvider\FaceLinkCP.dll"
  SetOutPath "$INSTDIR\setup"
  File "..\setup\install.ps1"
  SetOutPath "$INSTDIR\LoginLab"
  SetOutPath "$INSTDIR"

  SetOutPath "$INSTDIR\notices"
  File "..\notices\LLVM-MinGW.txt"
  SetOutPath "$INSTDIR"
  WriteUninstaller "$INSTDIR\uninstall.exe"
  CreateDirectory "$SMPROGRAMS\FaceLink"
  CreateShortCut "$SMPROGRAMS\FaceLink\FaceLink 监听器.lnk" "$INSTDIR\FaceLinkWatch.exe"
  CreateShortCut "$SMPROGRAMS\FaceLink\FaceLink 使用说明.lnk" "$INSTDIR\使用说明.txt"
  CreateShortCut "$SMPROGRAMS\FaceLink\卸载 FaceLink.lnk" "$INSTDIR\uninstall.exe"

  WriteRegStr HKLM "Software\FaceLinkDeploy07" "InstallDir" "$INSTDIR"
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

  StrCpy $BootArg ""
  SectionGetFlags 2 $0
  IntOp $0 $0 & 1
  StrCmp $0 0 +2
    StrCpy $BootArg "-BootLogin"

  DetailPrint "请绑定手机，核对证书和蓝牙地址。"
  ClearErrors
  ExecWait '"$INSTDIR\FaceLinkPair.exe" --setup' $0
  IfErrors pair_failed
  StrCmp $0 0 pair_ok
pair_failed:
  MessageBox MB_ICONSTOP "绑定未完成，未继续配置 Windows 登录。可重新运行安装包或卸载已解压的文件。"
  Abort
pair_ok:
  DetailPrint "请在本机 PowerShell 窗口手动输入当前账户与密码。"
  ClearErrors
  ExecWait '"$WINDIR\Sysnative\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy RemoteSigned -File "$INSTDIR\setup\install.ps1" $AutoStartArg $BootArg' $0
  IfErrors config_failed
  StrCmp $0 0 config_ok
config_failed:
  MessageBox MB_ICONSTOP "Windows 配置未完成。请检查账户、脚本执行策略和绑定文件，或从已安装的应用卸载。"
  Abort
config_ok:
SectionEnd

Section "2. 登录后自动启动托盘监听器（推荐）" SecAuto
  ; 仅作勾选项；实际由 SecCore 读取勾选状态后传递 -AutoStartWatcher 给 install.ps1
SectionEnd

Section /o "3. 开机和注销后人脸登录（实验性）" SecBoot
SectionEnd

!insertmacro MUI_FUNCTION_DESCRIPTION_BEGIN
  !insertmacro MUI_DESCRIPTION_TEXT ${SecBoot} "安装 FaceLinkBoot 服务。开机自动识别。注销后等 6 秒，再动鼠标或按空格。每组三轮，间隔 3 秒。失败后可手动再次触发。无活体检测，照片可能解锁电脑。仍可随时用 PIN 登录。"
  !insertmacro MUI_DESCRIPTION_TEXT ${SecCore} "安装程序文件并注册 Windows 锁屏凭据提供程序。安装时会弹出 PowerShell 窗口要求输入 Windows 登录密码（不是 PIN）。"
  !insertmacro MUI_DESCRIPTION_TEXT ${SecAuto} "登录 Windows 后自动在托盘启动 FaceLinkWatch，并立即启动一次；不勾选则每次登录后需手动运行 FaceLinkWatch.exe。"
!insertmacro MUI_FUNCTION_DESCRIPTION_END

Section "Uninstall"
  DetailPrint "移除 FaceLink 解锁组件（凭据提供程序、保存的密码、计划任务）..."
  nsExec::ExecToLog '"$WINDIR\Sysnative\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy RemoteSigned -File "$INSTDIR\setup\install.ps1" -Uninstall'
  Pop $0
  StrCmp $0 0 +3
    MessageBox MB_ICONSTOP "系统组件移除失败，请保留程序文件并检查 Windows 策略。"
    Abort
  Delete "$SMPROGRAMS\FaceLink\FaceLink 监听器.lnk"
  Delete "$SMPROGRAMS\FaceLink\FaceLink 使用说明.lnk"
  Delete "$SMPROGRAMS\FaceLink\卸载 FaceLink.lnk"
  RMDir "$SMPROGRAMS\FaceLink"
  Delete "$INSTDIR\FaceLink.exe"
  Delete "$INSTDIR\FaceLinkWatch.exe"
  Delete "$INSTDIR\FaceLinkBoot.exe"
  Delete "$INSTDIR\events.log"
  Delete "$INSTDIR\FaceLinkPair.exe"
  Delete "$INSTDIR\Start.cmd"
  Delete "$INSTDIR\README.md"
  Delete "$INSTDIR\使用说明.txt"
  Delete "$INSTDIR\setup\install.ps1"
  Delete "$INSTDIR\notices\LLVM-MinGW.txt"
  Delete "$INSTDIR\CredentialProvider\FaceLinkCP.dll"
  Delete "$INSTDIR\LoginLab\device.cer"
  Delete "$INSTDIR\LoginLab\device.cer.previous"
  Delete "$INSTDIR\LoginLab\device.sha256"
  Delete "$INSTDIR\LoginLab\phone.mac"
  Delete "$INSTDIR\uninstall.exe"
  RMDir "$INSTDIR\setup"
  RMDir "$INSTDIR\notices"
  RMDir "$INSTDIR\LoginLab"
  RMDir "$INSTDIR\CredentialProvider"
  RMDir "$INSTDIR"
  DeleteRegKey HKLM "Software\FaceLinkDeploy07"
  DeleteRegKey HKLM "${UNINST_KEY}"
SectionEnd
