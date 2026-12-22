#Requires -Version 5.1
<#
  FaceLink 锁屏解锁组件安装脚本（凭据提供程序 Credential Provider）

  用法（管理员 PowerShell）：
    powershell -ExecutionPolicy Bypass -File .\setup\install.ps1                 安装 / 更新
    powershell -ExecutionPolicy Bypass -File .\setup\install.ps1 -UpdatePassword 仅重置保存的密码
    powershell -ExecutionPolicy Bypass -File .\setup\install.ps1 -AutoStartWatcher 同时设置 FaceLinkWatch 开机自启
    powershell -ExecutionPolicy Bypass -File .\setup\install.ps1 -Uninstall      卸载并清除保存的密码
    powershell -ExecutionPolicy Bypass -File .\setup\install.ps1 -Resume             断点续装（复用已保存的密码，跳过询问）
    -NoSign   不签名直接安装（仅限关闭了 Smart App Control 的机器）

  它会做什么：
    1. 把 FaceLinkCP.dll 用本机自签代码签名证书签名后复制到 System32（受信任目录）
    2. 注册 COM 组件与 Credential Provider 注册表项
    3. 询问一次当前账户的 Windows 登录密码（微软账户密码，不是 PIN），
       用 DPAPI(LocalMachine) + 固定熵加密后存入 C:\ProgramData\FaceLink\credential.dat
       （该目录 ACL 仅 SYSTEM 与 Administrators 可访问）
    4. 把 LoginLab\device.cer 中的手机公钥转换为 BCrypt 公钥 blob（device.pub）
    5. 写入 HKLM\SOFTWARE\FaceLink（Enabled / UserSid / QualifiedUserName / LocalAccount）
    6. 记录当前默认登录提供程序到 HKLM\SOFTWARE\FaceLink\DefaultProvider，并创建隐藏计划任务
       "FaceLink Keep PIN Default"（SYSTEM，登录时触发）：人脸解锁成功后若 Windows 把
       LastLoggedOnProvider 记成了 FaceLink，会自动改回原来的 PIN/密码提供程序，
       保证锁屏界面和 Ctrl+Alt+Del 默认仍是 PIN 解锁。

  不会改动：PIN/密码/指纹等其他凭据提供程序的注册、Winlogon 的 DisableCAD/ExcludedCredentialProviders。
  注意：FaceLink 0.7 没有人脸活体检测，照片或视频也可能通过比对并解锁本机。
#>
[CmdletBinding()]
param(
    [switch]$Uninstall,
    [switch]$UpdatePassword,
    [switch]$Check,
    [switch]$NoSign,
    [switch]$AutoStartWatcher,
    [switch]$Resume
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Security

$ProviderGuid = '{C4E7A2D1-5B93-4F06-8A2E-1D7B6C3F9E02}'
$Root         = Split-Path -Parent $PSScriptRoot
$SourceDll    = Join-Path $Root 'CredentialProvider\FaceLinkCP.dll'
$DeviceCert   = Join-Path $Root 'LoginLab\device.cer'
$DeviceSha    = Join-Path $Root 'LoginLab\device.sha256'
$WatcherExe   = Join-Path $Root 'FaceLinkWatch.exe'
$DataDir      = Join-Path $env:ProgramData 'FaceLink'
$InstallDll   = Join-Path $env:SystemRoot 'System32\FaceLinkCP.dll'
$RegKey       = 'HKLM:\SOFTWARE\FaceLink'
$CpKey        = 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Authentication\Credential Providers\' + $ProviderGuid
$ClsidKey     = 'HKLM:\SOFTWARE\Classes\CLSID\' + $ProviderGuid + '\InprocServer32'
$ClsidRoot    = 'HKLM:\SOFTWARE\Classes\CLSID\' + $ProviderGuid
$CertSubject  = 'CN=FaceLink Local Code Signing'
$TaskName     = 'FaceLink Watcher'
$KeepTaskName = 'FaceLink Keep PIN Default'
$LogonUiKey   = 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Authentication\LogonUI'
$CpRoot       = 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Authentication\Credential Providers'
$NgcGuid      = '{D6886603-9D2F-4EB2-B667-1971041FA96B}'   # Windows Hello PIN (NGC Credential Provider)
$PinLogonGuid = '{cb82ea12-9f71-446d-89e1-8d0924e1256e}'   # PINLogonProvider (旧版 PIN)
$PwdGuid      = '{60b78e88-ead8-445c-9cfd-0b87f74ea6cd}'   # PasswordProvider
$Entropy      = [Text.Encoding]::UTF8.GetBytes('FaceLink.Credential.v1')

function Test-Admin {
    $id = [Security.Principal.WindowsIdentity]::GetCurrent()
    (New-Object Security.Principal.WindowsPrincipal($id)).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
}
function Say([string]$text, [string]$color = 'Gray') { Write-Host $text -ForegroundColor $color }
function Die([string]$text) { Say $text 'Red'; exit 1 }

function Test-PeX64([string]$path) {
    $fs = [IO.File]::OpenRead($path)
    try {
        $br = New-Object IO.BinaryReader($fs)
        if ($br.ReadUInt16() -ne 0x5A4D) { return $false }
        $fs.Position = 0x3C
        $pe = $br.ReadUInt32()
        $fs.Position = $pe
        if ($br.ReadUInt32() -ne 0x00004550) { return $false }
        return ($br.ReadUInt16() -eq 0x8664)
    } finally { $fs.Dispose() }
}

function Protect-Secret([string]$plain) {
    $bytes = [Text.Encoding]::Unicode.GetBytes($plain)
    try {
        return [Security.Cryptography.ProtectedData]::Protect($bytes, $Entropy, [Security.Cryptography.DataProtectionScope]::LocalMachine)
    } finally {
        if ($bytes) { [Array]::Clear($bytes, 0, $bytes.Length) }
    }
}

function Write-DevicePub([string]$cerPath, [string]$outPath) {
    $cert = New-Object System.Security.Cryptography.X509Certificates.X509Certificate2($cerPath)
    $rsa = [System.Security.Cryptography.X509Certificates.RSACertificateExtensions]::GetRSAPublicKey($cert)
    if (-not $rsa) { $rsa = $cert.PublicKey.Key }
    if (-not $rsa -or $rsa.KeySize -ne 2048) { throw 'device.cer 不是 2048 位 RSA 证书' }
    $p = $rsa.ExportParameters($false)
    $ms = New-Object IO.MemoryStream
    $bw = New-Object IO.BinaryWriter($ms)
    try {
        $bw.Write([uint32]0x31415352)            # BCRYPT_RSAPUBLIC_MAGIC 'RSA1'
        $bw.Write([uint32]($p.Modulus.Length * 8))
        $bw.Write([uint32]$p.Exponent.Length)
        $bw.Write([uint32]$p.Modulus.Length)
        $bw.Write([uint32]0)
        $bw.Write([uint32]0)
        $bw.Write([byte[]]$p.Exponent)
        $bw.Write([byte[]]$p.Modulus)
        $bw.Flush()
        [IO.File]::WriteAllBytes($outPath, $ms.ToArray())
    } finally { $bw.Dispose(); $ms.Dispose() }
}

function Set-DataDirAcl([string]$dir) {
    $acl = New-Object System.Security.AccessControl.DirectorySecurity
    $acl.SetAccessRuleProtection($true, $false)
    $inherit = [System.Security.AccessControl.InheritanceFlags]'ContainerInherit, ObjectInherit'
    $prop = [System.Security.AccessControl.PropagationFlags]::None
    foreach ($sid in 'S-1-5-18', 'S-1-5-32-544') {   # SYSTEM, Administrators
        $rule = New-Object System.Security.AccessControl.FileSystemAccessRule(
            (New-Object System.Security.Principal.SecurityIdentifier($sid)), 'FullControl', $inherit, $prop, 'Allow')
        $acl.AddAccessRule($rule)
    }
    Set-Acl -Path $dir -AclObject $acl
}

function Get-AccountInfo {
    $id = [Security.Principal.WindowsIdentity]::GetCurrent()
    $full = $id.Name
    $sid = $id.User.Value
    $userName = $full.Split('\')[-1]
    $domain = $full.Split('\')[0]
    if ($domain -ne $env:COMPUTERNAME) {
        Die "当前身份是 $full，不是本机的交互账户。请用你自己的账户登录后，右键 PowerShell『以管理员身份运行』再执行本脚本。"
    }
    if (-not ('FaceLinkAccountProbe' -as [type])) {
        Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class FaceLinkAccountProbe {
    [StructLayout(LayoutKind.Sequential)]
    struct USER_INFO_24 {
        public int internet_identity;
        public uint flags;
        public IntPtr internet_provider_name;
        public IntPtr internet_principal_name;
        public IntPtr user_sid;
    }
    [DllImport("netapi32.dll", CharSet = CharSet.Unicode)]
    static extern int NetUserGetInfo(string server, string user, int level, out IntPtr buf);
    [DllImport("netapi32.dll")]
    static extern int NetApiBufferFree(IntPtr buf);
    public static string Probe(string user) {
        IntPtr p;
        int rc = NetUserGetInfo(null, user, 24, out p);
        if (rc != 0) return "ERR:" + rc;
        try {
            USER_INFO_24 u = (USER_INFO_24)Marshal.PtrToStructure(p, typeof(USER_INFO_24));
            string prov = u.internet_provider_name == IntPtr.Zero ? "" : Marshal.PtrToStringUni(u.internet_provider_name);
            string princ = u.internet_principal_name == IntPtr.Zero ? "" : Marshal.PtrToStringUni(u.internet_principal_name);
            bool msa = u.internet_identity != 0 && string.Equals(prov, "MicrosoftAccount", StringComparison.OrdinalIgnoreCase);
            return (msa ? "1" : "0") + "|" + prov + "|" + princ;
        } finally { NetApiBufferFree(p); }
    }
}
'@
    }
    $probe = [FaceLinkAccountProbe]::Probe($userName)
    $isMsa = $false; $qualified = "$env:COMPUTERNAME\$userName"; $local = 1
    if ($probe -like 'ERR:*') {
        Say "  [警告] 无法读取账户类型($probe)，按本地账户处理：$qualified" 'Yellow'
    } else {
        $parts = $probe.Split('|')
        if ($parts[0] -eq '1' -and $parts[2]) {
            $isMsa = $true; $local = 0; $qualified = "MicrosoftAccount\$($parts[2])"
        }
    }
    return [pscustomobject]@{ FullName = $full; UserName = $userName; Sid = $sid; Qualified = $qualified; IsMsa = $isMsa; Local = $local }
}

function Read-SecretText([string]$prompt) {
    $sec = Read-Host $prompt -AsSecureString
    $bstr = [Runtime.InteropServices.Marshal]::SecureStringToBSTR($sec)
    try { return [Runtime.InteropServices.Marshal]::PtrToStringBSTR($bstr) }
    finally { [Runtime.InteropServices.Marshal]::ZeroFreeBSTR($bstr) }
}

function Get-SigningCert {
    $cert = Get-ChildItem Cert:\LocalMachine\My |
        Where-Object { $_.Subject -eq $CertSubject -and $_.HasPrivateKey -and ($_.EnhancedKeyUsageList | Where-Object { $_.ObjectId -eq '1.3.6.1.5.5.7.3.3' }) } |
        Sort-Object NotAfter -Descending | Select-Object -First 1
    if (-not $cert) {
        Say '  创建本机代码签名证书（自签）...' 'Gray'
        $cert = New-SelfSignedCertificate -Type CodeSigningCert -Subject $CertSubject -CertStoreLocation Cert:\LocalMachine\My `
            -KeyAlgorithm RSA -KeyLength 4096 -HashAlgorithm SHA256 -NotAfter (Get-Date).AddYears(5) `
            -KeyUsage DigitalSignature -TextExtension @('2.5.29.37={text}1.3.6.1.5.5.7.3.3')
    }
    # 证书临时文件放在数据目录（受限 ACL），不用 %TEMP%（8.3 短路径在部分环境不可靠）
    $cerPath = Join-Path $DataDir 'signing-public.cer'
    if (-not (Test-Path $DataDir)) { New-Item -ItemType Directory -Path $DataDir -Force | Out-Null }
    [IO.File]::WriteAllBytes($cerPath, $cert.Export([Security.Cryptography.X509Certificates.X509ContentType]::Cert))
    foreach ($store in 'Cert:\LocalMachine\Root', 'Cert:\LocalMachine\TrustedPublisher') {
        if (-not (Test-Path (Join-Path $store $cert.Thumbprint))) {
            Import-Certificate -FilePath $cerPath -CertStoreLocation $store | Out-Null
        }
    }
    try { [IO.File]::Delete($cerPath) } catch {}
    return $cert
}

function Get-RegStr([string]$path, [string]$name) {
    if (-not (Test-Path $path)) { return '' }
    $v = (Get-ItemProperty -Path $path -Name $name -ErrorAction SilentlyContinue).$name
    if ($null -eq $v) { return '' }
    return [string]$v
}

function Resolve-DefaultProvider {
    # 1) 已保存过（重装/更新）且不是我们自己：保留
    $saved = Get-RegStr $RegKey 'DefaultProvider'
    if ($saved -and ($saved -ine $ProviderGuid)) { return $saved }
    # 2) 系统当前记录的“上次成功登录提供程序”（本机有 PIN 时通常是 NGC PIN）
    $cur = Get-RegStr $LogonUiKey 'LastLoggedOnProvider'
    if ($cur -and ($cur -ine $ProviderGuid)) { return $cur }
    # 3) 退回到机器上存在的 PIN / 密码提供程序
    foreach ($g in @($NgcGuid, $PinLogonGuid, $PwdGuid)) {
        if (Test-Path (Join-Path $CpRoot $g)) { return $g }
    }
    return ''
}

# 把 LogonUI 的 LastLoggedOnProvider（主键 + SessionData\*）从 FaceLink 恢复为保存的 PIN/密码提供程序
function Restore-LastProvider([string]$def) {
    if (-not $def -or ($def -ieq $ProviderGuid)) { return $false }
    $changed = $false
    $targets = @($LogonUiKey)
    try {
        Get-ChildItem -Path (Join-Path $LogonUiKey 'SessionData') -ErrorAction Stop |
            ForEach-Object { $targets += $_.PSPath }
    } catch {}
    foreach ($t in $targets) {
        $cur = Get-RegStr $t 'LastLoggedOnProvider'
        if ($cur -and ($cur -ieq $ProviderGuid)) {
            try {
                Set-ItemProperty -Path $t -Name 'LastLoggedOnProvider' -Value $def -Type String -ErrorAction Stop
                $changed = $true
            } catch {}
        }
    }
    return $changed
}

function Install-KeepPinTask {
    $scriptPath = Join-Path $DataDir 'keep-pin-default.ps1'
    $body = @'
# FaceLink: 让锁屏默认登录方式保持为 PIN/密码，而不是 FaceLink 解锁磁贴。
# 只有“上次成功登录的提供程序”仍指向 FaceLink 时才改回保存的默认提供程序；
# 用户改用 PIN / 密码登录后系统记录已不是 FaceLink，本脚本不会改动。
$ours = '__PROVIDER__'
$key  = 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Authentication\LogonUI'
$def  = ''
try { $def = [string](Get-ItemProperty -Path 'HKLM:\SOFTWARE\FaceLink' -Name 'DefaultProvider' -ErrorAction Stop).DefaultProvider } catch {}
if ([string]::IsNullOrEmpty($def) -or ($def -ieq $ours)) { exit 0 }
for ($i = 0; $i -lt 8; $i++) {
    $targets = @($key)
    try {
        Get-ChildItem -Path (Join-Path $key 'SessionData') -ErrorAction Stop | ForEach-Object { $targets += $_.PSPath }
    } catch {}
    foreach ($t in $targets) {
        try {
            $cur = [string](Get-ItemProperty -Path $t -Name 'LastLoggedOnProvider' -ErrorAction Stop).LastLoggedOnProvider
            if ($cur -ieq $ours) {
                Set-ItemProperty -Path $t -Name 'LastLoggedOnProvider' -Value $def -Type String -ErrorAction Stop
            }
        } catch {}
    }
    Start-Sleep -Seconds 3
}
'@
    Set-Content -Path $scriptPath -Value $body.Replace('__PROVIDER__', $ProviderGuid) -Encoding UTF8
    $action = New-ScheduledTaskAction -Execute 'powershell.exe' -Argument ('-NoProfile -NonInteractive -WindowStyle Hidden -ExecutionPolicy Bypass -File "' + $scriptPath + '"')
    $trigger = New-ScheduledTaskTrigger -AtLogOn
    # 工作站解锁（PIN/密码/人脸解锁）会在 Security 日志留下 4624 LogonType=7，解锁后再兜底检查一次
    $sub = "<QueryList><Query Id='0' Path='Security'><Select Path='Security'>*[System[Provider[@Name='Microsoft-Windows-Security-Auditing'] and EventID=4624]] and *[EventData[Data[@Name='LogonType']='7']]</Select></Query></QueryList>"
    try {
        $evtClass = Get-CimClass -ClassName MSFT_TaskEventTrigger -Namespace Root/Microsoft/Windows/TaskScheduler -ErrorAction Stop
        $evt = New-CimInstance -CimClass $evtClass -ClientOnly
        $evt.Enabled = $true
        $evt.Subscription = $sub
        $evt.Delay = 'PT2S'
        $triggers = @($trigger, $evt)
    } catch {
        Say "  [提示] 无法创建解锁事件触发器($($_.Exception.Message))，仅使用登录触发器。" 'Yellow'
        $triggers = @($trigger)
    }
    $principal = New-ScheduledTaskPrincipal -UserId 'SYSTEM' -LogonType ServiceAccount -RunLevel Highest
    $settings = New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -ExecutionTimeLimit (New-TimeSpan -Minutes 2) -Hidden
    Register-ScheduledTask -TaskName $KeepTaskName -Action $action -Trigger $triggers -Principal $principal -Settings $settings `
        -Description '登录或解锁后若上次登录提供程序被记为 FaceLink，则恢复为 PIN/密码，保证锁屏默认仍为 PIN' -Force | Out-Null
}

function Show-Check {
    $admin = Test-Admin
    Say ("管理员权限        : " + $admin)
    try {
        $ai = Get-AccountInfo
        Say ("当前账户          : " + $ai.FullName + "  ->  " + $ai.Qualified + "  (SID " + $ai.Sid + ", " + $(if ($ai.IsMsa) { '微软账户' } else { '本地账户' }) + ")")
    } catch { Say ("当前账户探测失败  : " + $_.Exception.Message) 'Yellow' }
    Say ("源 DLL            : " + $SourceDll + "  ->  " + $(if (Test-Path $SourceDll) { if (Test-PeX64 $SourceDll) { '存在, x64' } else { '存在, 但不是 x64!' } } else { '缺失' }))
    Say ("device.cer        : " + $(if (Test-Path $DeviceCert) {
            $h = (Get-FileHash $DeviceCert -Algorithm SHA256).Hash
            if ((Test-Path $DeviceSha) -and ((Get-Content $DeviceSha -Raw).Trim() -ne $h)) { "存在, 但哈希与 device.sha256 不一致!" } else { '存在' }
        } else { '缺失' }))
    Say ("已安装 DLL        : " + $(if (Test-Path $InstallDll) { '存在' } else { '未安装' }))
    Say ("凭据提供程序注册  : " + $(if (Test-Path $CpKey) { '已注册' } else { '未注册' }))
    Say ("已保存的凭据      : " + $(if (Test-Path (Join-Path $DataDir 'credential.dat')) { '存在' } else { '不存在' }))
    Say ("设备公钥 blob     : " + $(if (Test-Path (Join-Path $DataDir 'device.pub')) { '存在' } else { '不存在' }))
    Say ("HKLM\SOFTWARE\FaceLink : " + $(if (Test-Path $RegKey) { '存在' } else { '不存在' }))
    $curProv = Get-RegStr $LogonUiKey 'LastLoggedOnProvider'
    $defProv = Get-RegStr $RegKey 'DefaultProvider'
    Say ("上次登录提供程序  : " + $(if ($curProv) { $curProv + $(if ($curProv -ieq $ProviderGuid) { '  (FaceLink)' } elseif ($curProv -ieq $NgcGuid) { '  (Windows Hello PIN)' } elseif ($curProv -ieq $PwdGuid) { '  (密码)' } else { '' }) } else { '(未设置)' }))
    Say ("已保存默认提供程序: " + $(if ($defProv) { $defProv } else { '(未保存)' }))
    Say ("PIN 提供程序注册  : " + $(if (Test-Path (Join-Path $CpRoot $NgcGuid)) { '完整 (NGC PIN)' } else { '未找到 NGC PIN 键' }))
    Say ("监听器自启任务    : " + $(if (Get-ScheduledTask -TaskName $TaskName -ErrorAction SilentlyContinue) { '已创建' } else { '未创建' }))
    Say ("保持 PIN 默认任务 : " + $(if (Get-ScheduledTask -TaskName $KeepTaskName -ErrorAction SilentlyContinue) { '已创建' } else { '未创建' }))
    $sac = (Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Control\CI\Policy' -ErrorAction SilentlyContinue).VerifiedAndReputablePolicyState
    Say ("Smart App Control : " + $(switch ($sac) { 1 { '开启(可能拦截自签组件)' } 2 { '评估模式' } 0 { '关闭' } default { '未知/未设置' } }))
}

# ============================================================================
if ($Check) { Show-Check; exit 0 }

if ($Uninstall) {
    if (-not (Test-Admin)) { Die '卸载需要管理员权限。' }
    Say '移除凭据提供程序注册...' 'Cyan'
    # 若上次登录提供程序被记成了 FaceLink，先恢复为原来的 PIN/密码提供程序
    $savedDef = Get-RegStr $RegKey 'DefaultProvider'
    if ($savedDef -and (Restore-LastProvider $savedDef)) {
        Say "  已将上次登录提供程序恢复为 $savedDef" 'Gray'
    }
    Remove-Item $CpKey -Recurse -Force -ErrorAction SilentlyContinue
    Remove-Item $ClsidRoot -Recurse -Force -ErrorAction SilentlyContinue
    Remove-Item $RegKey -Recurse -Force -ErrorAction SilentlyContinue
    Get-ScheduledTask -TaskName $TaskName -ErrorAction SilentlyContinue | Unregister-ScheduledTask -Confirm:$false
    Get-ScheduledTask -TaskName $KeepTaskName -ErrorAction SilentlyContinue | Unregister-ScheduledTask -Confirm:$false
    Get-Process FaceLinkWatch -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
    if (Test-Path $InstallDll) {
        try { Remove-Item $InstallDll -Force }
        catch {
            try { Move-Item $InstallDll ($InstallDll + '.old') -Force } catch {}
        }
    }
    if (Test-Path $DataDir) { Remove-Item $DataDir -Recurse -Force -ErrorAction SilentlyContinue }
    Say '已卸载 FaceLink 解锁组件（保存的密码与设备公钥已清除）。' 'Green'
    Say '自签证书仍保留在“本地计算机”证书存储中，如不再需要可在 certlm.msc 中手工删除 CN=FaceLink Local Code Signing。'
    Say '请注销或重启电脑，使登录界面不再加载旧的 FaceLinkCP.dll。' 'Yellow'
    exit 0
}

if (-not (Test-Admin)) { Die '安装/更新需要管理员权限。请右键“以管理员身份运行”PowerShell，再执行本脚本。' }

# ---- 检查源文件 ------------------------------------------------------------
if (-not (Test-Path $SourceDll)) { Die "找不到 $SourceDll，请先运行 CredentialProvider\build.ps1 编译。" }
if (-not (Test-PeX64 $SourceDll)) { Die "$SourceDll 不是 64 位 DLL。" }
if (-not (Test-Path $DeviceCert)) { Die "找不到 $DeviceCert，请先在 FaceLinkPair 中完成手机绑定。" }
if ((Test-Path $DeviceSha) -and ((Get-FileHash $DeviceCert -Algorithm SHA256).Hash -ne (Get-Content $DeviceSha -Raw).Trim())) {
    Die 'LoginLab\device.cer 与 device.sha256 不一致，请确认手机已正确绑定。'
}
$acct = Get-AccountInfo

# ---- 仅更新密码 ------------------------------------------------------------
if ($UpdatePassword) {
    if (-not (Test-Path $DataDir)) { Die '尚未安装，请先不带参数运行本脚本。' }
    Say "目标账户: $($acct.FullName)   ($($acct.Qualified))" 'Cyan'
    $pw1 = Read-SecretText "请输入 $($acct.UserName) 的 Windows 登录密码（微软账户密码，不是 PIN）"
    if ([string]::IsNullOrEmpty($pw1)) { Die '密码为空，已取消。' }
    $pw2 = Read-SecretText '请再次输入以确认'
    if ($pw1 -ne $pw2) { Die '两次输入不一致，已取消。' }
    $blob = Protect-Secret $pw1
    $pw1 = $null; $pw2 = $null
    [IO.File]::WriteAllBytes((Join-Path $DataDir 'credential.dat'), $blob)
    Say '密码已更新。' 'Green'
    exit 0
}

# ---- 完整安装 --------------------------------------------------------------
Say "FaceLink 解锁组件安装  账户: $($acct.FullName)" 'Cyan'
Say "  账户类型: $(if ($acct.IsMsa) { '微软账户（MicrosoftAccount）' } else { '本地账户' })    限定用户名: $($acct.Qualified)" 'Gray'
Say ''
Say '警告：当前 FaceLink 0.7 没有人脸活体检测，照片或视频也可能通过比对并解锁本机。' 'Yellow'
Say '将保存你的 Windows 登录密码（微软账户密码，不是 PIN），用 DPAPI 加密，仅 SYSTEM/管理员可读取。' 'Yellow'
Say ''

# 1) 数据目录与私有 ACL
if (-not (Test-Path $DataDir)) { New-Item -ItemType Directory -Path $DataDir -Force | Out-Null }
Set-DataDirAcl $DataDir

# 2) 保存密码（DPAPI LocalMachine + 固定熵）；-Resume 时复用上次已保存的 credential.dat
$credPath = Join-Path $DataDir 'credential.dat'
if ($Resume -and (Test-Path $credPath)) {
    Say '[复用] 已存在 credential.dat（-Resume，不再询问密码）' 'Green'
} else {
    if ($Resume) { Die '-Resume 需要已存在的 credential.dat，请先不带 -Resume 完成密码输入。' }
    $pw1 = Read-SecretText "请输入 $($acct.UserName) 的 Windows 登录密码（微软账户密码，不是 PIN）"
    if ([string]::IsNullOrEmpty($pw1)) { Die '密码为空，已取消。' }
    $pw2 = Read-SecretText '请再次输入以确认'
    if ($pw1 -ne $pw2) { Die '两次输入不一致，已取消。' }
    $blob = Protect-Secret $pw1
    $pw1 = $null; $pw2 = $null
    [IO.File]::WriteAllBytes($credPath, $blob)
    Say '[OK] 已保存加密凭据 credential.dat' 'Green'
}

# 3) 手机公钥 -> BCrypt blob
Write-DevicePub $DeviceCert (Join-Path $DataDir 'device.pub')
Say '[OK] 已写入 device.pub' 'Green'

# 4) HKLM 配置
New-Item -Path $RegKey -Force | Out-Null
Set-ItemProperty $RegKey -Name 'Enabled'           -Value 1                -Type DWord
Set-ItemProperty $RegKey -Name 'UserSid'           -Value $acct.Sid       -Type String
Set-ItemProperty $RegKey -Name 'QualifiedUserName' -Value $acct.Qualified -Type String
Set-ItemProperty $RegKey -Name 'LocalAccount'      -Value $acct.Local     -Type DWord
$defProv = Resolve-DefaultProvider
if ($defProv) {
    Set-ItemProperty $RegKey -Name 'DefaultProvider' -Value $defProv -Type String
    Say "[OK] 已记录原默认登录提供程序 DefaultProvider = $defProv（PIN/密码仍为锁屏默认）" 'Green'
} else {
    Remove-ItemProperty $RegKey -Name 'DefaultProvider' -ErrorAction SilentlyContinue
    Say '[提示] 未能识别原默认登录提供程序；FaceLink 解锁后如默认磁贴变成 FaceLink，可在“登录选项”中选择 PIN。' 'Yellow'
}

# 5) 签名并复制 DLL 到 System32
$stage = Join-Path $DataDir ('stage-' + [Guid]::NewGuid().ToString('N') + '.dll')
Copy-Item $SourceDll $stage -Force
if (-not $NoSign) {
    $cert = Get-SigningCert
    $sig = Set-AuthenticodeSignature -FilePath $stage -Certificate $cert -HashAlgorithm SHA256
    if ($sig.Status -notin 'Valid', 'UnknownError') { Die "签名失败: $($sig.Status) $($sig.StatusMessage)" }
    Say "[OK] 已签名 (证书 $($cert.Thumbprint.Substring(0,12))..., 状态 $($sig.Status))" 'Green'
} else {
    Say '[跳过] 未签名安装（-NoSign）' 'Yellow'
}
try {
    Copy-Item $stage $InstallDll -Force
} catch {
    # 旧 DLL 可能仍被 LogonUI 占用：改名后重试
    try {
        $old = $InstallDll + '.old'
        Remove-Item $old -Force -ErrorAction SilentlyContinue
        Move-Item $InstallDll $old -Force
        Copy-Item $stage $InstallDll -Force
    } catch {
        Remove-Item $stage -Force -ErrorAction SilentlyContinue
        Die "无法写入 $InstallDll（可能被登录界面占用）。请注销/重启后重新运行本脚本。"
    }
}
Remove-Item $stage -Force -ErrorAction SilentlyContinue
Say "[OK] 已复制到 $InstallDll" 'Green'

# 6) 注册 COM 与凭据提供程序
New-Item -Path $ClsidKey -Force | Out-Null
Set-ItemProperty $ClsidKey -Name '(default)'    -Value $InstallDll  -Type String
Set-ItemProperty $ClsidKey -Name 'ThreadingModel' -Value 'Apartment' -Type String
New-Item -Path $CpKey -Force | Out-Null
Set-ItemProperty $CpKey -Name '(default)' -Value 'FaceLink Face Unlock' -Type String
Say '[OK] 已注册 Credential Provider' 'Green'

# 7) 保持 PIN 为锁屏默认（登录后把被记成 FaceLink 的上次登录提供程序改回原值）
if ($defProv) {
    try {
        Install-KeepPinTask
        Say "[OK] 已创建隐藏计划任务: $KeepTaskName（SYSTEM，登录时触发）" 'Green'
    } catch {
        Say "  [警告] 创建 $KeepTaskName 失败: $($_.Exception.Message)。凭据提供程序仍会自行尝试恢复，且可用“登录选项”选 PIN。" 'Yellow'
    }
}

# 8) 可选：监听器登录自启
if ($AutoStartWatcher) {
    if (-not (Test-Path $WatcherExe)) { Say "  [警告] 找不到 $WatcherExe，跳过自启设置" 'Yellow' }
    else {
        $action  = New-ScheduledTaskAction -Execute $WatcherExe -WorkingDirectory $Root
        $trigger = New-ScheduledTaskTrigger -AtLogOn -User $acct.FullName
        $settings = New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -ExecutionTimeLimit ([TimeSpan]::Zero)
        Register-ScheduledTask -TaskName $TaskName -Action $action -Trigger $trigger -Settings $settings `
            -Description 'FaceLink 锁屏监听器（蓝牙人脸识别）' -Force | Out-Null
        Say "[OK] 已创建登录自启任务: $TaskName" 'Green'
        if (-not (Get-Process FaceLinkWatch -ErrorAction SilentlyContinue)) {
            try {
                Start-ScheduledTask -TaskName $TaskName
                Say '[OK] 已启动 FaceLinkWatch（托盘监听器）' 'Green'
            } catch {
                Say "  [提示] 未能立即启动监听器：$($_.Exception.Message)（重新登录后会自动启动）" 'Yellow'
            }
        } else {
            Say '[OK] FaceLinkWatch 已在运行' 'Green'
        }
    }
}

$sac = (Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Control\CI\Policy' -ErrorAction SilentlyContinue).VerifiedAndReputablePolicyState
if ($sac -eq 1) { Say '提示: Smart App Control 处于开启状态，可能拦截本地签名组件；如锁屏界面未出现 FaceLink 选项，请检查系统安全设置。' 'Yellow' }

Say ''
Say '安装完成。' 'Green'
Say '原有 PIN / 密码登录未被修改：锁屏默认仍是 PIN，Ctrl+Alt+Del 唤出的也是 PIN/密码界面；' 'Gray'
Say 'FaceLink 只是“登录选项”里多出的一个磁贴，仅在手机人脸识别通过后才自动提交' 'Gray'
Say '（成功后会自动把默认登录方式恢复为 PIN，见计划任务 FaceLink Keep PIN Default）。' 'Gray'
Say '下一步：' 'Cyan'
Say '  1. 无需重启：按 Win+L 锁屏时系统会按需启动 LogonUI 并加载 FaceLinkCP.dll（若锁屏未出现 FaceLink 选项，重启一次）。'
Say '  2. 确认托盘里 FaceLinkWatch 正在运行且已连接手机蓝牙（如未连接，先确保手机已与电脑蓝牙配对并打开 FaceLink App）。'
Say '  3. 锁屏 5 秒后移动鼠标/按键 -> 手机人脸识别 -> 通过后自动解锁；不触发人脸时照常输 PIN。'
Say '  如遇锁屏无法解锁：仍可点“登录选项”用 PIN/密码登录；应急撤销见 README 的“应急恢复”。' 'Gray'
