Set-Location $PSScriptRoot
$csc="$env:windir\Microsoft.NET\Framework64\v4.0.30319\csc.exe"
& $csc /nologo /target:winexe /out:FaceLinkPair.exe PairPhone.cs
if($LASTEXITCODE){throw "pairing build failed"}
& $csc /nologo /out:FaceLink.exe Link.cs Transport.cs
if($LASTEXITCODE){throw "manual build failed"}
& $csc /nologo /target:winexe /define:WATCH /out:FaceLinkWatch.exe Link.cs Unlock.cs Transport.cs Watch.cs WatchRetry.cs Feedback.cs LoginProbe.cs SessionTest\Client.cs SessionTest\Bridge.cs SessionTest\PhoneProof.cs
if($LASTEXITCODE){throw "watch build failed"}
