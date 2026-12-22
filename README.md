# FaceLink 0.7.2

用闲置安卓手机的前置摄像头做人脸比对，通过蓝牙把签名结果发给 Windows。原型以小米 MIX 2S（Android 10、MIUI 12.5）为测试设备，探索日常锁屏后的身份验证。

> **仅供实验。** 0.7 没有活体检测，照片或视频可能通过比对。设备签名只能证明结果来自持有对应私钥的设备。请优先使用独立模拟程序，避免在日常电脑上启用实验性登录组件。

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
- **地址配置** 先完成系统蓝牙配对。在本地构建手机端前，将 Probe.java 中的 CONFIGURE_PC_BLUETOOTH_ADDRESS 替换为电脑蓝牙地址（大写，冒号分隔）。电脑端通过环境变量 FACELINK_BT_ADDRESS 读取手机蓝牙地址。未配置时不接受连接。请勿将真实地址提交到公开仓库。
- **绑定** 打开手机应用，在电脑上启动 FaceLinkPair.exe，核对手机显示的指纹。重装后如果密钥发生变化，需要重新绑定。USB 仅用于读取公开证书，日常通信走蓝牙。

## 发布范围与风险

这是脱敏源码快照。没有发布 dist 安装包、APK、第三方工具和模型、设备证书、私钥、人脸模板、日志或个人账户数据。移动端源码由 0.8 回溯整理，保留 0.7 协议。

Windows 登录组件涉及系统注册和本机加密保存的账户密码。安装脚本会更改系统配置，请先审查代码并在可恢复的隔离环境中评估。公开版已移除安装包内的预绑定证书，安装脚本依赖本地设备绑定，不能直接作为开箱即用的发行包。仓库不保证真实锁屏解锁成功。
