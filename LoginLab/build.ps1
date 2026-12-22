Set-Location $PSScriptRoot
if(!(Test-Path ../tools/llvm-*/bin/x86_64-w64-mingw32-clang++.exe)){tar.exe -xf ../tools/llvm.zip -C ../tools; if($LASTEXITCODE){throw "LLVM extraction failed"}}
$cc=(Get-Item ../tools/llvm-*/bin/x86_64-w64-mingw32-clang++.exe).FullName
& $cc -std=c++17 -O2 -static -shared Provider.cpp -o FaceLinkPreview.dll -lshlwapi -ladvapi32 -lole32 -lnetapi32 -luuid
if($LASTEXITCODE){throw "native build failed"}
$csc="$env:windir\Microsoft.NET\Framework64\v4.0.30319\csc.exe"
$common=@('/nologo','/platform:x64','/define:WATCH','/r:System.Security.dll','Lab.cs','DeviceProof.cs','DemoVault.cs','Broker.cs','..\LoginProbe.cs','..\Link.cs','..\Transport.cs')
& $csc /target:exe /main:BrokerEntry /out:FaceLinkBroker.exe @common
if($LASTEXITCODE){throw 'broker failed'}
& $csc /target:winexe /main:Link /out:FaceLinkLab.exe @common
if($LASTEXITCODE){throw 'host failed'}
$proc=Start-Process ./FaceLinkLab.exe -ArgumentList '--selftest' -WindowStyle Hidden -Wait -PassThru
if($proc.ExitCode){throw "test failed"}





