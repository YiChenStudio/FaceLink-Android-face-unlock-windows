$ErrorActionPreference='Stop'
Set-Location $PSScriptRoot
if(!(Test-Path tools/jdk-17*)){tar.exe -xf tools/jdk.zip -C tools; if($LASTEXITCODE){throw "JDK extraction failed"}}
$env:JAVA_HOME=(Get-Item tools/jdk-17*).FullName
$env:Path="$env:JAVA_HOME\bin;$env:Path"
$bt='tools/android-14'
$jar='tools/android-10/android.jar'
function Check-Build {if($LASTEXITCODE){throw "Build failed $LASTEXITCODE"}}
$outDir="tools/build-"+[guid]::NewGuid().ToString("N")
New-Item -Force -Type Directory "$outDir/classes","$outDir/dex","$outDir/pkg/lib/arm64-v8a","$outDir/pkg/assets" |Out-Null
if($env:FACELINK_SIGNING_KEY){
 $signingKey=$env:FACELINK_SIGNING_KEY
 if(!(Test-Path $signingKey) -or !$env:FACELINK_SIGNING_PASSWORD){throw 'Release key or password missing'}
 $passArg="env:FACELINK_SIGNING_PASSWORD"
}else{$signingKey="tools/test.jks";$passArg="pass:android"}
if(!(Test-Path $signingKey)){keytool -genkeypair -keystore tools/test.jks -storepass android -keypass android -alias test -keyalg RSA -dname CN=FaceLinkTest -validity 3650; Check-Build}
javac -encoding UTF-8 -source 8 -target 8 -bootclasspath "$jar;$bt/core-lambda-stubs.jar" -d "$outDir/classes" -cp tools/classes.jar Main.java Probe.java Faces.java DeviceProof.java ExposureGate.java
Check-Build
jar cf tools/input.jar -C "$outDir/classes" .
& "$bt/d8.bat" --lib $jar --min-api 26 --output "$outDir/dex" tools/input.jar tools/classes.jar
Check-Build
& "$bt/aapt.exe" package -f -M AndroidManifest.xml -I $jar -F tools/base.apk
Check-Build
Copy-Item tools/jni/arm64-v8a/*.so "$outDir/pkg/lib/arm64-v8a"
Copy-Item tools/face_detection_yunet_2023mar.onnx,tools/face_recognition_sface_2021dec.onnx "$outDir/pkg/assets"
Copy-Item notices "$outDir/pkg/assets/" -Recurse -Force
jar uf tools/base.apk -C "$outDir/dex" classes.dex -C "$outDir/pkg" lib -C "$outDir/pkg" assets
Check-Build
& "$bt/zipalign.exe" -f 4 tools/base.apk tools/aligned.apk
Check-Build
& "$bt/apksigner.bat" sign --ks $signingKey --ks-pass $passArg --out FaceLink.apk tools/aligned.apk
Check-Build
& "$bt/apksigner.bat" verify FaceLink.apk; Check-Build
