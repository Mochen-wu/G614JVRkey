# G614JVRkey

把华硕 ROG 笔记本键盘的**私有 N‑Key 热键报告**翻译成 macOS 认识的原生按键。一个 Lilu 插件（内核扩展）。

Turns the ASUS ROG keyboard's **vendor N‑Key hotkey report** into native macOS keys. A Lilu plugin (kernel extension).

- 目标设备 / Target device：`0x0B05:0x19B6`（ASUS `N-KEY Device`）
- 目标系统 / Target OS：macOS 26（Darwin 25），x86_64
- 依赖 / Requires：Lilu（OpenCore 注入）

---

## 中文

### 背景

华硕键盘的 F 行、M 键（奥创/Armoury Crate 里自定义的按键）**不走标准 HID 键盘集合**，而是塞在厂商报告里（Report ID `0x5A`）。macOS 收到这种报告只会当未知厂商数据丢掉，所以这些键在 Mac 上等于不存在。

这个 kext 的做法是：在内核里拦下 IOHIDFamily 的 `AppleUserHIDDevice::handleReportWithTime`，把 `0x5A` 报告里的码取出来，再通过一个**自己发布的虚拟 HID 键盘**送出系统认识的键。

### 键位映射

| N-Key 码（RID `0x5A`） | 物理键 | 输出到 macOS |
|---|---|---|
| `0x20` | `Fn`+`F7` | 屏幕亮度 +（Consumer `0x6F`） |
| `0x10` | `Fn`+`F8` | 屏幕亮度 −（Consumer `0x70`） |
| `0x7C` | M3 | `F13` |
| `0xAE` | M4 | `F14` |
| `0x38` | M5 | `F15` |
| 其他 | — | 全部释放 |

> 注意：M4 与某个 Fn 组合共用 `0xAE`，两者都会输出 `F14`。裸 `Fn` 键本 kext 不处理。

### 工作原理

1. Lilu 插件启动，等待 `com.apple.iokit.IOHIDFamily` 加载完成。
2. 通过 `KernelPatcher::routeMultiple` 把 `AppleUserHIDDevice::handleReportWithTime` 换成自己的实现。
3. 用 `IOService::addMatchingNotification` 盯住 VID/PID 为 `0x0B05/0x19B6` 的设备，并核对其报告描述符里确实有 Report ID `0x5A`，避免误抓同厂其他设备。
4. 报告处理：
   - 3 字节 `02 30 00` 厂商报告直接吞掉（返回成功，不让它变成杂散事件）；
   - 6 字节且首字节为 `0x5A` 的报告，把第 2 字节（热键码）压进 32 项环形队列，再 `thread_call_enter` 叫醒工作线程。
5. 工作线程首次运行时，在 `IOResources` 上 attach 一个 `G614VirtualHotkeys : IOHIDDevice`，注册两份报告：
   - Report 1：3 位，对应 `F13`–`F15`，外加 5 位填充；
   - Report 2：2 位，对应亮度加/减。
6. 发送前去重（`sentKeys` / `sentBrightness`），状态没变就不重复发；队列满说明丢了状态转换，会先把队列清空并补发一次「全部释放」，防止粘键。
7. 设备终止（拔掉/休眠重启枚举）时清空状态并释放按键。

### 安装

1. 把 `G614JVRkey.kext` 放进 `EFI/OC/Kexts/`。
2. `config.plist → Kernel → Add` 里加一条，**顺序必须在 Lilu 之后**：

   | 键 | 值 |
   |---|---|
   | `BundlePath` | `G614JVRkey.kext` |
   | `ExecutablePath` | `Contents/MacOS/G614JVRkey` |
   | `PlistPath` | `Contents/Info.plist` |
   | `Identifier` | `org.g614jvr.G614JVRkey` |

3. **删掉旧的 `G814Keys.kext` 及其配置项**，否则会有两个虚拟键盘同时注入。
4. 首次使用请留一份可回滚的 EFI。

### 验证

```bash
log show --last boot --predicate 'process == "kernel"' | grep g614jvrkey
```

成功时应看到三条：

```
g614jvrkey: AppleUserHIDDevice::handleReportWithTime routed
g614jvrkey: N-KEY 0b05:19b6 registry id 0x... taken
g614jvrkey: virtual keyboard published
```

若第一条是 `not routed`，说明 IOHIDFamily 的符号没对上（系统版本不匹配），热键不会被处理。

### 引导参数

| 参数 | 作用 |
|---|---|
| `-g614jvrkeyoff` | 完全不加载本插件 |
| `-g614jvrkeydbg` | 打开调试日志（需 DEBUG 版 Lilu） |

### 兼容性

- **只要是同款键盘**（USB HID 接口、VID `0x0B05`、PID `0x19B6`、描述符里带 Report ID `0x5A` 的厂商报告），**大概率可以直接用这个 kext**，不用改代码。
- 换机型只需核对码表：不同的 ROG 型号，`0x5A` 里各键的码值可能不同，改 `runWorker()` 里那串三元表达式即可。
- 只处理 `0x5A` 这一路；`0x5D` 等其他私有报告没有接管，仍由系统忽略。

### 构建

需要 [acidanthera/MacKernelSDK](https://github.com/acidanthera/MacKernelSDK) 和一份带 `Contents/Resources/Headers`、`Contents/Resources/Library` 的 Lilu（DEBUG 版即可，编译期只用到头文件与 `plugin_start.cpp`）。

```bash
make MKSDK=/path/to/MacKernelSDK LILU=/path/to/Lilu.kext
# 产物：build/G614JVRkey.kext
```

### 已知限制

- 与用户态工具 `G614JVR2-Hotkeys` **不能同时运行**，会重复注入同一批按键；测 kext 前先把它停掉。
- 未处理裸 `Fn` 修饰键（AppleHIDKeyboard 的 Fn 语义需要另一套实现）。
- 码表来自 G614JVR（ROG 枪神 8）实测，其他机型未验证。
- 不做任何固件写入，只读报告。

### 许可

BSD-3-Clause，源自 [victorwitkamp/G814Keys](https://github.com/victorwitkamp/G814Keys)（commit `7cb679f`），本仓库在其基础上改名与整理。

---

## English

### What it does

On ASUS ROG laptops the F-row and the Armoury Crate "M" keys are **not** part of the standard HID keyboard collection. They arrive in a vendor report (Report ID `0x5A`), which macOS discards as unknown vendor data.

This kext hooks `AppleUserHIDDevice::handleReportWithTime` inside IOHIDFamily, extracts the hotkey code from those `0x5A` reports, and re-emits it through a virtual `IOHIDDevice` that macOS understands.

### Mapping

| N-Key code (`0x5A`) | Physical key | Emitted |
|---|---|---|
| `0x20` | `Fn`+`F7` | Brightness up (Consumer `0x6F`) |
| `0x10` | `Fn`+`F8` | Brightness down (Consumer `0x70`) |
| `0x7C` | M3 | `F13` |
| `0xAE` | M4 | `F14` |
| `0x38` | M5 | `F15` |

M4 shares code `0xAE` with one Fn combination, so both produce `F14`. The bare `Fn` key is intentionally not handled.

### Install

Drop `G614JVRkey.kext` into `EFI/OC/Kexts/`, add a `Kernel → Add` entry **after Lilu** with `Identifier = org.g614jvr.G614JVRkey`, and remove the old `G814Keys.kext`. Keep a backup EFI for the first boot.

### Compatibility

Same keyboard (`0x0B05:0x19B6` with a Report ID `0x5A` vendor report) **very likely works as is** — the code is keyed on the device and its descriptor, not on the model string. Other models only need the code table in `runWorker()` adjusted.

### Build

```bash
make MKSDK=/path/to/MacKernelSDK LILU=/path/to/Lilu.kext
```
### 致谢

感谢openAi 豆包 Ai

### License

BSD-3-Clause. Derived from [victorwitkamp/G814Keys](https://github.com/victorwitkamp/G814Keys) (commit `7cb679f`).
