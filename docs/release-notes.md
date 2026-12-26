# Sidetone Lite v1.1.0

## 中文

一个轻量、原生、低占用的 Windows 麦克风耳返工具。纯原生 C++20 单文件 exe 仅 **86.5 KiB**（88,576 字节、无壳压缩，仅依赖 8 个 Windows 系统 DLL），无 Electron、浏览器或后台服务。

### 主要更新

- **全新工业极简硬件界面**：哑光工业石墨灰 + 极简纯白 + 信号橙 `#FF5722` 配色（`392×286`）、DWM 无缝标题栏、凹陷增益显示舱、14 段门控后峰值保持 LED 电平表、17 刻度精密机械推子与 60 fps 三次缓动机械 LED 拨动开关。
- **原生极致瘦身**：从 ~310 KiB 瘦身至 **86.5 KiB**（无壳压缩），使用 Win32 `_beginthreadex`、`-fno-exceptions -fno-rtti`、`noexcept_runtime.cpp` 与 MSVCRT 格式化；实测工作集约 18.9 MiB / 私有内存约 5.4 MiB / 6 线程。
- **规避大声后变小声的软件侧诱因**：采集流优先使用 `AudioCategory_Other` + `AUDCLNT_STREAMOPTIONS_RAW`，绕过系统/驱动通讯增强（AGC/AEC），失败时自动回退；输出流同步改用 `AudioCategory_Other`，减少触发 Windows 通信降音。
- **面向 RAW 麦的专业级噪声门**：100 Hz 侧链高通滤波、3/25 ms RMS 包络检波、双阈值滞回（默认 `-50 / -56 dBFS`）、140 ms 保持、4/180 ms VCA 平滑斜坡及 20 Hz 每声道输出去直流滤波；悬停“噪声门”键帽滚轮或按 `←`/`→` 可调 `-60` 至 `-24 dB` 并自动持久化。
- **门控后电平表与系统麦健康提示**：14 段 LED 电平表在门控后/增益前采样，静音干净归零；零轮询显示周期、`RAW` 标记与系统麦百分比，静音时高亮提醒。
- **代码模块化与 13 项自动化测试**：新增 `com_utils.h`、`audio_pipeline.*`、`ui_metrics.h`、`ui_theme.*` 与 `noexcept_runtime.cpp`，启用 `-Wall -Wextra` 零警告构建，13 项单测全通过。
- **协议与仓库更新**：许可证变更为 **MITNC-1.1**（MIT + No Capture License）；新增工业极简头图、信号流架构图与 Issue/PR 模板。

下载 **SidetoneLite.exe** 后直接运行即可，无需安装。建议使用有线耳机。

## English

A lightweight, native, low-overhead microphone sidetone tool for Windows — a pure native C++20 single-file executable of **86.5 KiB** (88,576 bytes, zero packers, exact 8 Windows system DLLs) with no Electron, browser, or background service.

### Highlights

- **Minimalist Industrial Hardware UI:** Matte industrial graphite, stark white, and signal orange (`#FF5722`) interface (`392×286`), seamless DWM title bar, recessed gain display bay, 14-segment post-gate peak-hold LED meter, 17-tick machined horizontal fader, and 60 fps cubic-eased mechanical LED slide switch.
- **Ultra-lean native build:** Slimmed from ~310 KiB down to **86.5 KiB** (zero packers) using Win32 `_beginthreadex`, `-fno-exceptions -fno-rtti`, `noexcept_runtime.cpp`, and MSVCRT formatting; ~18.9 MiB working set / ~5.4 MiB private memory / 6 threads.
- **Bypasses voice APO interference:** Capture prefers `AudioCategory_Other` + `AUDCLNT_STREAMOPTIONS_RAW` to avoid driver/OS AGC & AEC attenuation with automatic fallback; render also uses `AudioCategory_Other` to minimize communications ducking.
- **Studio-grade RAW-mic noise gate:** 100 Hz sidechain HPF, 3/25 ms RMS envelope follower, dual-threshold hysteresis (default `-50 / -56 dBFS`), 140 ms hold, 4/180 ms VCA smooth ramp, and per-channel 20 Hz output DC blocker; scroll over the Noise Gate keycap (or press `Left`/`Right`) to tune `-60` to `-24 dB` with automatic INI persistence.
- **Post-gate LED meter & mic health:** 14-segment LED meter sampled post-gate/pre-gain so gated silence drops cleanly to zero, plus a zero-polling display showing stream period, `RAW` status, Windows mic percentage, and mute warnings.
- **Cleaner architecture & 13 automated tests:** Extracted `com_utils.h`, `audio_pipeline.*`, `ui_metrics.h`, `ui_theme.*`, and `noexcept_runtime.cpp`, enabled `-Wall -Wextra` zero-warning builds, and expanded unit tests to 13 passing checks.
- **License & repository polish:** Switched license to **MITNC-1.1** (MIT + No Capture License); added industrial hero banner, updated signal-flow diagram, and Issue/PR templates.

Download **SidetoneLite.exe** and run it directly; no installation required. Wired headphones are recommended.
