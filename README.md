# FaceLink 0.7.3

用闲置安卓手机的前置摄像头做人脸比对，通过蓝牙把签名结果发给 Windows。原型以小米 MIX 2S（Android 10、MIUI 12.5）为测试设备，探索日常锁屏后的身份验证。

> **仅供实验。** 0.7 没有活体检测，照片或视频可能通过比对。设备签名只能证明结果来自持有对应私钥的设备。请优先使用独立模拟程序，避免在日常电脑上启用实验性登录组件。

## 0.7.3 实验预发布

[下载 Windows x64、Android ARM64 和 SHA-256 校验文件](https://github.com/YiChenStudio/FaceLink-0.7/releases/tag/v0.7.3)

**请先阅读** · Windows 安装器和登录 DLL 没有发布者签名，系统策略可能阻止使用。请勿关闭系统防护。此版本会注册 Windows Credential Provider，并在识别成功后向 Windows 自动提交本机保存的密码。密码由 DPAPI 以计算机范围加密，文件存放在 C:\ProgramData\FaceLink，访问权限限于管理员和 SYSTEM。管理员权限或本机失陷可能导致密码泄露。仅建议使用隔离测试机和测试账户，勿在主力电脑上部署。

### 初次配置

1. 先确认能用原来的 PIN 或密码登录 Windows，准备可恢复的测试环境。已安装旧版 Windows 组件时请勿直接覆盖。
2. 在系统蓝牙设置里配对电脑和手机。手机安装 ARM64 APK（Android 8 及以上，主要面向 Android 10）。公开版使用独立包名 local.facelink.public07，不继承旧模板和密钥。请停止旧版蓝牙服务。
3. 在手机应用中选择已配对的电脑，录入人脸并做一次本机比对。点「导出设备公开证书」，把 FaceLink-public.cer 复制到电脑，启动蓝牙服务。
4. 在 Windows 10/11 x64 上使用当前登录的管理员账户运行安装包。选择刚才的 .cer 文件，照手机界面填写 16 位指纹。再填写**手机**蓝牙地址，可在手机系统的状态信息中查看。手机应用里选中电脑后显示的是电脑地址。
5. 在本机 PowerShell 窗口手动输入当前账户。微软账户填邮箱，本地账户填用户名。再输入两次 Windows 密码，不能填 PIN。程序核对当前账户和两次输入的一致性，不验证密码是否能登录。不要把密码发到聊天或 GitHub。
6. 查看托盘连接状态。未选择自启动时，从开始菜单打开 FaceLink 监听器。测试时可按 Win+L，等待 5 秒后再移动鼠标。失败后等 3 秒再试一次。

### 重新配置和卸载

更换手机或重装后密钥变化时，退出托盘监听器，重新运行同版安装包完成绑定和账号确认。若遇到问题，先通过 Windows 登录选项使用原有 PIN 或密码，在「设置 → 应用」卸载 FaceLink 并重启。卸载会移除本版本的登录组件、账户配置和已保存密码。手机人脸模板单独在应用内删除。

## 0.7.2 更新

- **手机端** 首次比对未检测到人脸、距离太远、画面质量不足或相似度未达标时，间隔 450 毫秒再取一帧。每轮最多 4 次，成功即停，限时 7 秒。多人入镜时结束本轮。人脸录入保持单次采集。
- **闪退修复** 改用单帧预览回调，退出时取消待执行的取帧任务，再注销回调、停止预览并释放相机，修复 0.7.1 在 MIX 2S 上本机比对时的闪退。
- **Windows 端** 锁屏 5 秒后移动鼠标或按键触发第一轮。若手机返回上述比对失败或多人入镜，等失败提示结束 3 秒后再移动鼠标或按键，可触发第二轮。冷却期间的操作不会排队。每次锁屏最多两轮。
- **兼容性** 保持原有蓝牙协议、相似度门槛和设备签名校验。手机端重试和电脑端再次触发分别由两端实现。

重试逻辑测试见 [VerifyRetryTest.java](VerifyRetryTest.java) 和 [WatchRetryTests.cs](WatchRetryTests.cs)。

## 工作流程

1. Windows 通过蓝牙 RFCOMM 向已配对手机发起请求。
2. 手机在本地用 OpenCV YuNet 检测人脸，用 SFace 比对已录入的模板。相似度门槛为 0.50。
3. 手机使用 Android Keystore 中的设备私钥签署挑战和比对结果。电脑用绑定的公开证书验证，模拟程序显示验证结果。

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
- **打包** Windows 安装器使用 NSIS 3，需先运行 desktop.ps1 和 CredentialProvider/build.ps1，创建 dist 目录后编译 installer/FaceLink.nsi。Android 发布构建使用环境变量 FACELINK_SIGNING_KEY 与 FACELINK_SIGNING_PASSWORD 指定私有签名材料。不配置时仅生成开发测试包。

## 发布范围

公开构建不预置账户、蓝牙地址、绑定证书、人脸模板、日志或私钥。公开安装包仅放在 GitHub Releases。第三方组件的许可文件见 [notices](notices)。Android 使用 OpenCV 4.10.0、YuNet 和 SFace，模型随 APK 分发。

0.7.3 完成了源码编译、组件自检和安装包内容检查，尚未在全新 Windows 与 Android 设备上完成端到端安装和解锁测试。
