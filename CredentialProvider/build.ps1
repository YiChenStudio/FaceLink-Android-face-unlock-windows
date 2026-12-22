param([switch]$NoTest)
Set-Location $PSScriptRoot
$ErrorActionPreference = 'Stop'
$cc = (Get-ChildItem ..\tools\llvm-*\bin\x86_64-w64-mingw32-clang++.exe | Select-Object -First 1).FullName
if (-not $cc) { throw 'LLVM toolchain not found under tools\llvm-*' }
$libs = @('-lole32', '-lshlwapi', '-ladvapi32', '-lsecur32', '-lcredui', '-lcrypt32', '-lbcrypt', '-luser32', '-lgdi32', '-luuid')

Write-Host 'building FaceLinkCP.dll (production) ...'
& $cc -std=c++17 -O2 -static -shared FaceLinkCP.cpp -o FaceLinkCP.dll @libs
if ($LASTEXITCODE) { throw 'production build failed' }

if ($NoTest) { exit 0 }

Write-Host 'building FaceLinkCP.test.dll ...'
& $cc -std=c++17 -O2 -static -shared -DFACELINK_TESTING FaceLinkCP.cpp -o FaceLinkCP.test.dll @libs
if ($LASTEXITCODE) { throw 'test dll build failed' }

Write-Host 'building FaceLinkCPSelfTest.exe ...'
& $cc -std=c++17 -O2 -static SelfTest.cpp -o FaceLinkCPSelfTest.exe @libs
if ($LASTEXITCODE) { throw 'self-test build failed' }

Write-Host 'running self-test ...'
& .\FaceLinkCPSelfTest.exe .\FaceLinkCP.test.dll
if ($LASTEXITCODE) { throw 'self-test failed' }
