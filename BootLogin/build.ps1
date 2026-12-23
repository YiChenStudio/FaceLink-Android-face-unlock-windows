$ErrorActionPreference='Stop'
Set-Location $PSScriptRoot
$csc="$env:windir\Microsoft.NET\Framework64\v4.0.30319\csc.exe"
$common=@('/nologo','/platform:x64','/r:System.ServiceProcess.dll','/r:System.Security.dll','Boot.cs','..\Transport.cs','..\SessionTest\Bridge.cs','..\SessionTest\PhoneProof.cs','..\LoginProbe.cs')
& $csc /target:winexe /out:FaceLinkBoot.exe @common
if($LASTEXITCODE){throw "Boot service build"}
if(Test-Path Tests.cs){
 & $csc /out:BootTests.exe /main:BootTests @common Tests.cs
 if($LASTEXITCODE){throw "tests build"}
 & ./BootTests.exe
 if($LASTEXITCODE){throw "tests failed"}
}
