# G614JVRkey

将华硕 ROG G614JVR 内置 N-Key 键盘的灯光与奥创热键映射为 macOS 可识别的 HID 输入。通过 OpenCore 加载的 Lilu 插件。

A Lilu plugin that translates selected ASUS ROG G614JVR N-Key hotkeys into standard macOS HID input.

- 目标设备 / Target device: ASUS N-Key USB HID, `0x0B05:0x19B6`
- 目标系统 / Target OS: macOS 26 (Darwin 25), x86_64
- 运行依赖 / Runtime dependency: Lilu, loaded by OpenCore

## 中文

### 键位映射

| N-Key 报告 `0x5A` 的热键码 | 物理键 | macOS 输出 |
|---|---|---|
| `0x10` | Fn+F7 | 屏幕亮度减，Consumer `0x70` |
| `0x20` | Fn+F8 | 屏幕亮度加，Consumer `0x6F` |
| `0x7C` | M3 | F13 |
| `0xAE` | M4 | F14 |
| `0x38` | M5 / 奥创 | F15 |

M4 与一个 Fn 组合共用 `0xAE`，两者都会输出 F14。M1、M2 继续走系统已有的音量键路径。本版本的映射范围是上表所列热键。

### 工作原理

插件通过 Lilu 挂钩 IOHIDFamily 的 `AppleUserHIDDevice::handleReportWithTime`。它按 VID/PID 匹配内置键盘，并检查报告描述符里是否带有 Report ID `0x5A`。macOS 用户态也曾读到这些厂商报告及其 HID usage，映射把它们转换为系统可直接执行的亮度和键盘事件。

- 仅对匹配设备拦截三字节输入报告 `02 30 00`。它表示 Consumer Power（`0x0C:0x0030`），实测会伴随裸 Fn 和部分 Fn 组合键出现。
- 从六字节 `0x5A` 输入报告的第二个字节提取热键码，排入 32 项队列。工作线程用虚拟 `IOHIDDevice` 发出键盘或消费者控制报告。
- 输出按状态去重。收到清零报告、队列溢出或设备终止时安排释放，以防粘键。其他报告继续交给原驱动。插件不会发出固件命令。

### 安装与回退

1. 在备用 EFI 的 `EFI/OC/Kexts/` 放入 `G614JVRkey.kext`。
2. 在 `config.plist → Kernel → Add` 中添加下表条目，排在 Lilu 后面。移除或禁用旧 `G814Keys.kext` 的加载项，并停掉用户态热键测试程序，避免两个版本同时处理键盘。
3. 用与 EFI 同版本的 `ocvalidate` 检查配置，再从备用 EFI 启动。需要回退时可禁用该条目或恢复备份。 [OpenCore 配置文档](https://github.com/acidanthera/OpenCorePkg/blob/master/Docs/Configuration.tex)

| 字段 | 值 |
|---|---|
| `BundlePath` | `G614JVRkey.kext` |
| `ExecutablePath` | `Contents/MacOS/G614JVRkey` |
| `PlistPath` | `Contents/Info.plist` |
| `Enabled` | `true` |
| `Arch` | `x86_64` |

Bundle ID `org.g614jvr.G614JVRkey` 位于 kext 自带的 `Info.plist`。

### 构建和验证

在 macOS 上用 Apple Clang、MacKernelSDK 和包含 `Contents/Resources/Headers`、`Contents/Resources/Library` 的 Lilu 构建包，例如带 SDK 资源的 DEBUG 版。

```sh
make MKSDK=/path/to/MacKernelSDK LILU=/path/to/Lilu.kext
# build/G614JVRkey.kext
```

```sh
log show --last boot --predicate 'process == "kernel" AND eventMessage CONTAINS[c] "g614jvrkey"'
```

日志中的 `routed`、N-Key 的 `taken` 和 `virtual keyboard published` 分别对应挂钩、设备匹配和虚拟设备发布。如果出现 `not routed`，先检查当前系统构建上的 IOHIDFamily 符号和 Lilu 挂钩结果。然后实测普通打字、M1/M2、亮度变化、F13–F15 的按下与松开，以及睡眠唤醒后的行为。

- `-g614jvrkeyoff`：禁用插件。
- `-g614jvrkeydbg`：启用调试日志，使用支持对应日志的 Lilu DEBUG 构建。

**验证范围**：G614JVR 的码表来自 Windows USB 抓包和 macOS 原始 HID 日志。Power 过滤测试版与用户态亮度、F13–F15 输出分别通过了实测。合并后的 kext 仍应在目标系统上独立验收。其他机型需核对报告布局和码表，即使 VID/PID 一样也应先测试。

## English

G614JVRkey hooks `AppleUserHIDDevice::handleReportWithTime`, matches the ASUS N-Key device by VID/PID and its report descriptor, and queues hotkey transitions for a kernel virtual HID device. It filters the matched keyboard's spurious Consumer Power input `02 30 00`.

| Code in report `0x5A` | Physical key | Output |
|---|---|---|
| `0x10` | Fn+F7 | Brightness down (Consumer `0x70`) |
| `0x20` | Fn+F8 | Brightness up (Consumer `0x6F`) |
| `0x7C` | M3 | F13 |
| `0xAE` | M4 | F14 |
| `0x38` | M5 / Armoury Crate | F15 |

M4 shares its code with one Fn combination, and both emit F14. Bare Fn is outside the scope of this release. Firmware commands are outside the scope of the driver.

**Build and install.** Use Apple Clang, MacKernelSDK, and a Lilu build containing the plugin SDK. Run `make MKSDK=/path/to/MacKernelSDK LILU=/path/to/Lilu.kext`. Place `build/G614JVRkey.kext` in `EFI/OC/Kexts/` and add it after Lilu using the fields above. Disable the old G814Keys entry and stop the user-space mapper. Test using a backup EFI.

**Verify.** Check the boot log for `routed`, `taken`, and `virtual keyboard published`. Confirm normal typing, M1/M2, brightness, F13–F15 press and release, and behaviour after sleep/wake. The G614JVR Power-filter test build and user-space mappings were tested separately. Verify the combined kext on the target macOS build.

## 参考与致谢 / References and credits

- 上游代码、N-Key 报告挂钩及 Power 过滤思路 / Upstream code, N-Key hook, and Power filtering. [victorwitkamp/G814Keys](https://github.com/victorwitkamp/G814Keys/tree/7cb679f)
- 华硕私有码和 N-Key 报告行为对照 / Cross-reference for ASUS vendor usages and report behaviour. [Linux hid-asus](https://github.com/torvalds/linux/blob/master/drivers/hid/hid-asus.c)
- 虚拟 HID 事件和 Fn 方案调研 / Virtual HID events and previously explored Fn behaviour. [Karabiner-Elements](https://github.com/pqrs-org/Karabiner-Elements/blob/main/DEVELOPMENT.md) · [Karabiner-DriverKit-VirtualHIDDevice](https://github.com/pqrs-org/Karabiner-DriverKit-VirtualHIDDevice)
- 插件接口、内核构建和引导配置 / Plugin API, kernel build, and boot configuration. [Lilu](https://github.com/acidanthera/Lilu) · [MacKernelSDK](https://github.com/acidanthera/MacKernelSDK) · [OpenCorePkg](https://github.com/acidanthera/OpenCorePkg)

感谢设备所有者提供 Windows 和 macOS 抓包并进行实机测试。感谢 **OpenAI Codex** 和 **豆包 AI（Doubao AI）** 协助分析、实现与整理文档。

Thanks to the device owner for the Windows and macOS captures and hands-on testing, and to **OpenAI Codex** and **Doubao AI** for assistance with analysis, implementation, and documentation.

## 许可 / License

BSD-3-Clause. Derived from G814Keys commit `7cb679f`. Keep the upstream copyright notice and license when redistributing. [Upstream license](https://github.com/victorwitkamp/G814Keys/blob/7cb679f/LICENSE)
