# FaceLink

[English](README.md) · **简体中文**

让闲置的旧安卓手机变废为宝，用前置摄像头为 Windows 实现静默人脸解锁。

我用小米 MIX 2S（Android 10、MIUI 12.5）和自己的 Windows 电脑**跑通了从锁屏到自动解锁的全流程**。回到电脑前，动一下鼠标，看向手机，识别通过后电脑就会自动解锁。手机可以一直息屏，日常使用只需蓝牙连接。

> **仅供实验。** 0.7 没有活体检测，照片或视频可能解锁电脑。Windows 端会在本机加密保存登录密码。建议只在隔离测试机上使用，并保留原有 PIN 或密码登录方式。

## 怎么用

[下载 Windows 和 Android 安装包 · v0.7.9 预发布版](https://github.com/YiChenStudio/FaceLink-Android-face-unlock-windows/releases/tag/v0.7.9)

实测跑通的是我的个人版本。公开版改用了独立的安卓包名和首次绑定流程，尚未在全新设备上完成端到端验证。

### 1. 设置手机

1. 在系统蓝牙设置中把手机和电脑配对。手机安装 ARM64 版 APK（Android 8 及以上），打开 FaceLink 并允许使用相机。
2. 点「选择已配对的电脑」，选中你的电脑。把手机固定在显示器旁，前摄对准自己，点「录入本人人脸」，再用「本机比对」确认能识别。
3. 点「导出设备公开证书」，将 FaceLink-public.cer 复制到电脑，然后点「启动蓝牙服务」。

### 2. 设置电脑

1. 在 Windows 10/11 x64 上，用当前登录的管理员账户运行安装包，选择刚复制的 .cer 文件。
2. 输入手机应用显示的 **16 位设备公钥指纹** 和 **手机的蓝牙地址**。手机地址通常在「设置 → 关于手机 → 状态信息」中，应用里选中电脑后显示的是电脑地址。
3. 在本机 PowerShell 窗口输入当前 Windows 账号。微软账户填邮箱，本地账户填用户名。按提示输入两次 Windows **密码**，这里不能填 PIN。安装器只核对账号和两次输入是否一致，不验证密码能否登录。
4. 确认系统托盘里的 FaceLink 显示蓝牙已连接。如果没有勾选自启动，从开始菜单打开「FaceLink 监听器」。

### 3. 试一次锁屏解锁

按 **Win + L** 锁屏，等 **5 秒**，再移动鼠标或按一下空格，看向手机前摄。手机每轮最多比对 4 次，成功后电脑自动解锁。

如果第一轮失败，等失败提示结束 **3 秒**，再移动鼠标或按键即可重试一轮。仍然失败时，用原来的 PIN 或密码登录。

### 4. 开机和注销后人脸登录

安装 Windows 版时勾选第 3 项「开机和注销后人脸登录」。默认关闭，建议同时保留托盘自启动以支持日常锁屏。先确认原 PIN 可用，保持手机蓝牙服务开启，安装后重启电脑一次。

- **重启电脑**时，出现登录界面后看向手机即可，电脑自动发起识别。
- **手动注销**后，FaceLink 会等你再次操作，以免刚注销又自动登录。注销后至少等 **6 秒**，再移动鼠标或按空格，看向手机前摄。前 5 秒的输入会被忽略。
- **Win + L 锁屏**后，仍由托盘程序按上节的方式触发。

开机或注销后识别未通过时，电脑等待 **3 秒**自动重试，含首轮最多 **3 轮**。每轮都重新发起签名验证。签名无效、比对超时或登录组件拒绝结果时停止。随时可用原 PIN 登录。

FaceLinkBoot 服务以 LocalService 身份常驻，使用桌面时处于空闲状态。注销后登录组件只返回近期是否有输入，不记录按键内容或鼠标坐标。服务事件写入安装目录下的 events.log，卸载时一并移除。

## 安装前须知

- Windows 安装器、服务和登录 DLL 未做发布者签名，系统策略可能阻止使用。请勿关闭系统防护。
- 安装器会注册 Windows Credential Provider。识别成功后，登录组件会自动向 Windows 提交本机保存的密码。密码通过计算机范围的 DPAPI 加密，保存在 C:\ProgramData\FaceLink，访问权限限于管理员和 SYSTEM。拥有本机管理员权限的人可能获取密码。
- 如果装过旧版，请先停止旧版蓝牙服务，卸载旧版 Windows 组件并重启，再安装新版。公开版安卓应用需要重新录入人脸并绑定电脑。

### 重新配置和卸载

更换手机或重装后密钥变化时，退出托盘监听器，重新运行同版安装包。如需开机和注销后登录，请再次勾选第 3 项，完成绑定后重启电脑。若遇到问题，先通过 Windows 登录选项使用原有 PIN 或密码，在「设置 → 应用」卸载 FaceLink 并重启。卸载会移除本版本的登录组件、账户配置和已保存密码。手机人脸模板单独在应用内删除。

## Android 0.7.7 · 相机启动提速

本机和蓝牙比对均始终启用「快速取帧」和「加速首帧」。界面已移除这两个开关，仍可单独设置振动。

- **相机启动** · 在启动预览前注册首帧回调，支持的 16:9 摄像头优先使用 1280 × 720。若提前注册失败，则改在预览启动后请求取帧。
- **自动曝光** · 亮度稳定时，最早从第 4 帧开始比对，否则最多等到第 10 帧。录入仍使用第 10 帧。
- **人脸比对** · 已有模板时预加载模型，优先尝试上次匹配成功的画面方向，在关闭相机的同时返回结果。重试间隔为 260 毫秒，匹配阈值与签名校验保持不变。

我用小米 MIX 2S 测试个人版 0.7.6，某次息屏测试中首帧耗时 484 毫秒，从移动鼠标到 Windows 解锁共用 1.37 秒。个人版 0.7.7 的一次本机比对耗时 0.90 秒。以上均为单次实测，公开版仍需端到端验证。

取帧逻辑和测试见 [ExposureGate.java](ExposureGate.java) 与 [ExposureGateTest.java](ExposureGateTest.java)。

## 0.7.2 更新

- **手机端** 首次比对未检测到人脸、距离太远、画面质量不足或相似度未达标时，间隔 450 毫秒再取一帧。每轮最多 4 次，成功即停，限时 7 秒。多人入镜时结束本轮。人脸录入保持单次采集。
- **闪退修复** 改用单帧预览回调，退出时取消待执行的取帧任务，再注销回调、停止预览并释放相机，修复 0.7.1 在 MIX 2S 上本机比对时的闪退。
- **Windows 端** 锁屏 5 秒后移动鼠标或按键触发第一轮。若手机返回上述比对失败或多人入镜，等失败提示结束 3 秒后再移动鼠标或按键，可触发第二轮。冷却期间的操作不会排队。每次锁屏最多两轮。
- **兼容性** 保持原有蓝牙协议、相似度门槛和设备签名校验。手机端重试和电脑端再次触发分别由两端实现。

重试逻辑测试见 [VerifyRetryTest.java](VerifyRetryTest.java) 和 [WatchRetryTests.cs](WatchRetryTests.cs)。

## 工作原理

1. Windows 通过蓝牙 RFCOMM 向已配对手机发起请求。
2. 手机在本地用 OpenCV YuNet 检测人脸，用 SFace 比对已录入的模板。相似度门槛为 0.50。
3. 手机使用 Android Keystore 中的设备私钥签署挑战和比对结果。电脑用绑定的公开证书验签。验证通过后，登录组件向 Windows 提交凭据，由系统完成解锁。

本版使用 `FACELINK-LAB-2`。0.8 增加了活体分数并切换协议，不能直接混用。

## 代码导航

| 路径 | 内容 |
| --- | --- |
| [Main.java](Main.java)、[Probe.java](Probe.java) | Android 界面、蓝牙服务和相机调用 |
| [Faces.java](Faces.java)、[DeviceProof.java](DeviceProof.java) | 本地人脸模板、比对和设备签名 |
| [Transport.cs](Transport.cs)、[Watch.cs](Watch.cs) | Windows 蓝牙连接、托盘监听 |
| [PairPhone.cs](PairPhone.cs) | 通过 USB 调试或手动导入公开证书，核对手机显示的 16 位指纹 |
| [LoginLab](LoginLab) | 独立模拟界面和验证测试 |
| [EnvTest](EnvTest)、[SessionTest](SessionTest) | Windows 服务环境与跨会话诊断 |
| [CredentialProvider](CredentialProvider)、[setup](setup)、[installer](installer) | 实验性 Windows 登录组件及安装脚本源码 |

## 构建与本地配置

- **Windows** 在 64 位 Windows 上使用 PowerShell 7 运行 ./desktop.ps1，编译手动测试、托盘和配对工具。脚本使用 .NET Framework 4.x 的 C# 编译器。原生 C++ 项目另需 LLVM-MinGW，工具目录为 tools/llvm-*/bin。
- **Android** [build.ps1](build.ps1) 使用 JDK 17、Android SDK、OpenCV Android 的 classes.jar 和 arm64-v8a 原生库、YuNet 2023mar 与 SFace 2021dec 模型。依赖按脚本中的 tools 目录结构自行准备。脚本生成的测试签名仅供本地开发。
- **打包** Windows 安装器使用 NSIS 3，需先运行 desktop.ps1、BootLogin/build.ps1 和 CredentialProvider/build.ps1，创建 dist 目录后编译 installer/FaceLink.nsi。Android 发布构建使用环境变量 FACELINK_SIGNING_KEY 与 FACELINK_SIGNING_PASSWORD 指定私有签名材料。不配置时仅生成开发测试包。

## 发布范围

公开构建不预置账户、蓝牙地址、绑定证书、人脸模板、日志或私钥。公开安装包仅放在 GitHub Releases。第三方组件的许可文件见 [notices](notices)。Android 使用 OpenCV 4.10.0、YuNet 和 SFace，模型随 APK 分发。

0.7.9 完成了源码编译、组件自检和安装包内容检查，尚未在全新 Windows 与 Android 设备上完成端到端安装和解锁测试。
