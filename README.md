# FaceLink

**English** · [简体中文](README.zh-CN.md)

Give an old Android phone a second life as a hands-free way to unlock your Windows PC. FaceLink uses the phone’s front camera to recognize you over Bluetooth. The phone screen can stay off.

I tested **the full flow from a locked desktop to automatic unlock** on my Windows PC with a Xiaomi MIX 2S running Android 10 and MIUI 12.5. When I return to my desk, I move the mouse and look at the phone. Once it recognizes me, Windows unlocks.

> **Experimental use only.** FaceLink 0.7 has no liveness detection. A photo or video could unlock your PC. The Windows component stores an encrypted copy of your sign-in password locally. Use an isolated test PC and keep your PIN or password available.

## Getting started

[Download the Windows and Android installers · v0.7.10 prerelease](https://github.com/YiChenStudio/FaceLink-Android-face-unlock-windows/releases/tag/v0.7.10)

I tested my personal build end to end. The public build uses a separate Android package and a new pairing flow. It still needs a full test on a fresh Windows and Android setup.

### 1. Set up your phone

1. Pair the phone and PC in Bluetooth settings. Install the ARM64 APK on your phone (Android 8 or later), open FaceLink, and grant camera access when prompted.
2. Tap **Choose a paired PC** (选择已配对的电脑) and select your computer. Mount the phone next to your monitor with its front camera facing you.
3. Tap **Enroll my face** (录入本人人脸), then **Test on this phone** (本机比对) to check that it recognizes you.
4. Tap **Export public certificate** (导出设备公开证书). Copy `FaceLink-public.cer` to the PC, then tap **Start Bluetooth service** (启动蓝牙服务).

### 2. Set up your PC

1. On Windows 10 or 11 (x64), run the installer using the administrator account you’re signed in to. Select the `.cer` file you copied from the phone.
2. Enter the **16-character fingerprint** shown in FaceLink and **your phone’s Bluetooth address**. Look under **Settings → About phone → Status** for the phone’s address. The address shown next to the selected PC in FaceLink belongs to the PC.
3. In the local PowerShell window, enter your Microsoft account email or local Windows username. Enter your Windows **password** twice. A PIN won’t work here. The installer checks that the account matches the signed-in user and that both password entries match. It doesn’t test whether Windows accepts the password.
4. Check the FaceLink icon in the system tray for a Bluetooth connection. If you left automatic startup off, open **FaceLink Watcher** (FaceLink 监听器) from the Start menu.

### 3. Try unlocking Windows

Press **Win + L**, wait **5 seconds**, then move the mouse or press Space and look at the phone’s front camera. The phone tries up to four times in one round. Windows unlocks on a successful match.

After any missed match, wait **3 seconds** after the alert ends, then move the mouse or press Space. You can repeat this as often as needed. Input during the cooldown is ignored.

### 4. Sign in after restarting or signing out

Select **开机和注销后人脸登录** (option 3) in the Windows installer. This optional service is off by default. Keep the tray startup option enabled for everyday screen locks. Confirm that your PIN works and leave the phone’s Bluetooth service running. Restart Windows once after installation.

- **Restart** — Look at the phone when the sign-in screen appears. FaceLink starts automatically.
- **Sign out** — FaceLink waits for fresh input so you can leave the desk without immediately signing back in. Wait at least **6 seconds** after signing out, then move the mouse or press Space and look at the phone. The first 5 seconds of input are ignored.
- **Win + L** — The tray app handles screen locks as described above.

After a missed match at startup or after sign-out, FaceLink waits **3 seconds** before retrying, for up to **3 rounds per group**. If all three miss, wait 4 seconds, then move the mouse or press Space to start another group. There is no limit on manually triggered groups. The camera stays idle between groups. Each round uses a fresh signed challenge. Invalid signatures, verification timeouts or a rejected submission stop the attempt. You can use your PIN at any time.

FaceLinkBoot runs as LocalService and stays idle during desktop use. After sign-out, the sign-in component reports only whether it saw recent input. It records no keys or mouse coordinates. Service events go to events.log in the installation folder. Uninstalling removes the service and its log.

## Before you install

- The Windows installer, service and sign-in DLL are unsigned. Windows security policies may block them. Keep your security protections enabled.
- The installer registers a Windows Credential Provider. After a successful match, it submits the saved password to Windows. FaceLink encrypts the password with machine-scoped DPAPI and stores it in `C:\ProgramData\FaceLink`. File access is restricted to administrators and SYSTEM. A local administrator may be able to recover the password.
- If you used an earlier build, stop its Bluetooth service first. Uninstall the older Windows component and restart before upgrading. You’ll need to enroll your face and pair the PC again in the public Android app.

### Pair again or uninstall

If the phone key changes, quit the tray app and run the same Windows installer again. Re-select option 3 if you use it, bind the new certificate and restart Windows.

To remove FaceLink, sign in with your usual PIN or password under **Sign-in options**, uninstall FaceLink in **Settings → Apps**, and restart the PC. This removes the Windows sign-in component, account configuration, and saved password. Delete the face template separately in the phone app.

## Android 0.7.7 · Faster camera startup

Fast capture and first-frame acceleration are always on for local and Bluetooth verification. The two switches have been removed. You can still turn vibration on or off.

- **Camera startup.** FaceLink requests the first frame before starting the preview and prefers 1280 × 720 on compatible 16:9 cameras. If early registration fails, it requests a frame after preview starts.
- **Exposure.** Matching can start as early as frame 4 if brightness stabilizes. Otherwise the app waits up to frame 10. Enrollment still uses frame 10.
- **Recognition.** The app preloads the models when a template exists, tries the last successful rotation first, and returns results while the camera shuts down. The retry interval is 260 ms. The match threshold and signature checks are unchanged.

On my MIX 2S, one screen-off test with my personal 0.7.6 build took 484 ms to receive the first frame and 1.37 seconds from mouse input to Windows unlocking. One local match on 0.7.7 took 0.90 seconds. These are individual measurements on my device. The public build still needs end-to-end testing.

See [ExposureGate.java](ExposureGate.java) and [ExposureGateTest.java](ExposureGateTest.java).

## Changes in 0.7.2

- **Android retries.** If the camera sees no face, the face is too far away, the image quality is poor, or the similarity score is too low, FaceLink waits 450 ms before capturing another frame. Each round ends after four attempts or seven seconds, whichever comes first. A match or multiple faces ends the round immediately. Enrollment still uses a single capture.
- **Camera crash fix.** The app now requests one preview frame at a time. It cancels pending captures, removes the callback, and stops the preview before releasing the camera. This fixes a crash during local verification on the MIX 2S in 0.7.1.
- **Windows retries.** Mouse or keyboard input can trigger the first round five seconds after locking. After any of the recognition failures above, including multiple faces, fresh input can trigger one more round after a three-second cooldown. Input during the cooldown is ignored. This two-round limit was removed in 0.7.10.
- **Compatibility.** The Bluetooth protocol, similarity threshold, and signature checks are unchanged. Android handles retries within a round. Windows handles the second round.

See [VerifyRetryTest.java](VerifyRetryTest.java) and [WatchRetryTests.cs](WatchRetryTests.cs) for retry tests.

## How it works

1. Windows sends a request to the paired phone over Bluetooth RFCOMM.
2. The phone runs OpenCV YuNet locally to detect a face and SFace to compare it with the enrolled template. The similarity threshold is 0.50.
3. The phone signs the challenge and match result with its private key in Android Keystore. The PC verifies the signature against the paired certificate. If verification succeeds and the face matches, the Credential Provider submits the credentials to Windows, which handles the unlock.

This release uses `FACELINK-LAB-2`. Version 0.8 adds a liveness score and uses a different protocol. The two versions are incompatible.

## Code guide

| Files | Purpose |
| --- | --- |
| [Main.java](Main.java), [Probe.java](Probe.java) | Android UI, Bluetooth service, and camera capture |
| [Faces.java](Faces.java), [DeviceProof.java](DeviceProof.java) | Local face templates, matching, and device signatures |
| [Transport.cs](Transport.cs), [Watch.cs](Watch.cs) | Windows Bluetooth connection and tray app |
| [PairPhone.cs](PairPhone.cs) | Certificate import over USB debugging or from a file, and fingerprint confirmation |
| [LoginLab](LoginLab) | Standalone simulation and verification tests |
| [EnvTest](EnvTest), [SessionTest](SessionTest) | Windows service and cross-session diagnostics |
| [CredentialProvider](CredentialProvider), [setup](setup), [installer](installer) | Experimental Windows sign-in component and installer scripts |

## Building from source

- **Windows.** Run `./desktop.ps1` in PowerShell 7 on 64-bit Windows to build the manual test utility, tray app, and pairing tool. The script uses the .NET Framework 4.x C# compiler. Native C++ projects also require LLVM-MinGW under `tools/llvm-*/bin`.
- **Android.** [build.ps1](build.ps1) requires JDK 17, the Android SDK, OpenCV Android’s `classes.jar` and `arm64-v8a` libraries, and the YuNet 2023mar and SFace 2021dec models. Place these dependencies under `tools` as shown in the script. The generated test key is for local development only.
- **Packaging.** For Windows, run `desktop.ps1`, `BootLogin/build.ps1` and `CredentialProvider/build.ps1`, create `dist`, then compile `installer/FaceLink.nsi` with NSIS 3. For Android releases, set `FACELINK_SIGNING_KEY` and `FACELINK_SIGNING_PASSWORD` in the build environment. Without them, the script produces a development build.

## Release contents

Public builds include no preset accounts, Bluetooth addresses, paired device certificates, face templates, logs, or private keys. Installers are available through GitHub Releases. The Android APK includes OpenCV 4.10.0 and the YuNet and SFace models. See [notices](notices) for third-party licenses.

Version 0.7.10 passed compilation, component self-tests, and package inspection. End-to-end installation and unlocking on fresh devices remain unverified.
