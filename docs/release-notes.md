# Sidetone Lite v1.1.0

## 中文

一个轻量、原生、低占用的 Windows 麦克风实时耳返工具。单文件原生 exe 仅约 **86.5 KiB**（无壳压缩），免安装、不联网、不录音、无后台服务。

### 主要更新

- **全新工业极简硬件界面**：哑光石墨灰 + 纯白 + 信号橙 `#FF5722` 配色（`392×286`）、DWM 无缝标题栏、17 刻度精密推子、60 fps 缓动机械 LED 拨动开关，并同步更新多尺寸应用图标与仓库头图。
- **原生极致瘦身**：可执行文件精简至约 **86.5 KiB**（无壳压缩，仅依赖 Windows 系统组件），保持极低内存与空闲零定时唤醒。
- **优先原始（RAW）采集**：尽量绕过系统/驱动自动增益与语音增强干预，不支持时自动平滑回退，同时减少触发通信降音。
- **面向 RAW 麦的可调噪声门**：滤除直流偏置、低频轰鸣与单采样毛刺，默认兼顾轻声说话与干净关门；悬停“噪声门”键帽滚轮（或焦点选中后按 `←`/`→`）可在 `-60 ~ -24 dB` 间实时调节并持久化保存。
- **14 段门控后 LED 电平表与系统麦提示**：电平表采样于门控后、增益前，静音干净归零；实时显示流周期、`RAW` 状态与系统麦音量/静音提醒。
- **许可证变更**：协议更新为 **MITNC-1.1**（MIT + No Capture License，Source-Available，非 OSI 开源协议）。

下载 **SidetoneLite.exe** 后直接运行即可，无需安装。建议使用有线耳机。

## English

A lightweight, native, low-overhead Windows microphone sidetone tool — a single native executable of about **86.5 KiB** (zero packers), offline with no installation, no recording, and no background service.

### Highlights

- **Minimalist Industrial Hardware UI:** Matte graphite, stark white, and signal orange (`#FF5722`) layout (`392×286`), seamless DWM title bar, 17-tick machined fader, 60 fps eased mechanical LED slide switch, plus refreshed multi-size app icon and hero banner.
- **Ultra-lean native binary:** Slimmed down to about **86.5 KiB** (zero packers, Windows system DLLs only) with minimal memory footprint and zero idle timer wakeups.
- **RAW capture preference:** Prefers raw microphone capture to reduce OS/driver AGC and voice-processing interference with automatic fallback, while minimizing communications ducking.
- **Tunable RAW-mic noise gate:** Filters DC offset, low-frequency rumble, and isolated spikes while preserving soft speech; scroll over the Noise Gate button (or press `←`/`→` when focused) to tune `-60 ~ -24 dB` with persistent settings.
- **14-segment post-gate LED meter & mic health:** Metered post-gate and pre-gain so gated silence drops cleanly to zero, alongside stream period, `RAW` status, and Windows mic volume/mute alerts.
- **License update:** Switched to **MITNC-1.1** (MIT + No Capture License — source-available, not an OSI-approved open-source license).

Download **SidetoneLite.exe** and run it directly — no installation required. Wired headphones are recommended.
