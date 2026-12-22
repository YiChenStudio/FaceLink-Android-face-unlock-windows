$ErrorActionPreference='Stop'
Set-Location $PSScriptRoot
if(!(Test-Path tools/jdk-17*)){tar.exe -xf tools/jdk.zip -C tools; if($LASTEXITCODE){throw "JDK extraction failed"}}
$env:JAVA_HOME=(Get-Item tools/jdk-17*).FullName
$env:Path="$env:JAVA_HOME\bin;$env:Path"
$bt='tools/android-14'
$jar='tools/android-10/android.jar'
function Check-Build {if($LASTEXITCODE){throw "Build failed $LASTEXITCODE"}}
New-Item -Force -Type Directory classes,dex | Out-Null
$signingKey="tools/test.jks"
if(!(Test-Path $signingKey)){keytool -genkeypair -keystore tools/test.jks -storepass android -keypass android -alias test -keyalg RSA -dname CN=FaceLinkTest -validity 3650; Check-Build}
javac -encoding UTF-8 -source 8 -target 8 -bootclasspath "$jar;$bt/core-lambda-stubs.jar" -d classes -cp tools/classes.jar Main.java Probe.java Faces.java DeviceProof.java
Check-Build
jar cf tools/input.jar -C classes .
& "$bt/d8.bat" --lib $jar --min-api 26 --output dex tools/input.jar tools/classes.jar
Check-Build
& "$bt/aapt.exe" package -f -M AndroidManifest.xml -I $jar -F tools/base.apk
Check-Build
New-Item -Force -Type Directory tools/pkg/lib/arm64-v8a,tools/facepkg/assets | Out-Null
Copy-Item tools/jni/arm64-v8a/*.so tools/pkg/lib/arm64-v8a
Copy-Item tools/face_*.onnx tools/facepkg/assets
jar uf tools/base.apk -C dex classes.dex -C tools/pkg lib -C tools/facepkg assets
Check-Build
& "$bt/zipalign.exe" -f 4 tools/base.apk tools/aligned.apk
Check-Build
& "$bt/apksigner.bat" sign --ks $signingKey --ks-pass pass:android --out FaceLink.apk tools/aligned.apk
Check-Build
& "$bt/apksigner.bat" verify FaceLink.apk; Check-Build






