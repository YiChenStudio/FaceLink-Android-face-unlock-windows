Set-Location $PSScriptRoot
$ErrorActionPreference='Stop'
$base=Get-Content ../EnvTest/Probe.in -Raw
$i=$base.IndexOf('  int sz=4;')
$j=$base.IndexOf('  Log("READY");')
$base=$base.Substring(0,$i)+'  new Thread(Listen){IsBackground=true}.Start();'+$base.Substring($j)
$base=$base.Substring(0,$base.IndexOf(' protected override void OnSessionChange'))+$base.Substring($base.IndexOf(' static void Sc('))
$base.Replace('class EnvironmentCheck:','partial class EnvironmentCheck:').Replace('FaceLinkEnvTest','FaceLinkSessionTest') | Set-Content Service.cs -Encoding utf8BOM
$cert=[IO.File]::ReadAllBytes((Resolve-Path ../LoginLab/device.cer).Path)
if((Get-FileHash ../LoginLab/device.cer).Hash -ne (Get-Content ../LoginLab/device.sha256 -Raw).Trim()){throw "Check phone binding"}
(Get-Content Server.in -Raw).Replace('USER_SID',[Security.Principal.WindowsIdentity]::GetCurrent().User.Value).Replace('CERTIFICATE_DATA',[Convert]::ToBase64String($cert)) | Set-Content Server.cs -Encoding utf8BOM
$csc="$env:windir\Microsoft.NET\Framework64\v4.0.30319\csc.exe"
& $csc /nologo /target:winexe /platform:x64 /r:System.ServiceProcess.dll /r:System.Security.dll /out:Probe.exe Service.cs Server.cs Bridge.cs PhoneProof.cs ..\LoginProbe.cs
if($LASTEXITCODE){throw 'service build'}
& $csc /nologo /out:Check.exe Check.cs Bridge.cs PhoneProof.cs
if($LASTEXITCODE){throw 'check build'}

