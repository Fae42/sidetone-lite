# Sidetone Lite v1.1.0

## 中文

一个轻量、原生、低占用的 Windows 麦克风耳返工具。单文件 exe 约 **310 KiB**，无 Electron、浏览器或后台服务。

### 主要更新

- **全新深色声卡风格界面**：双缓冲 GDI+ 矢量自绘、DWM 无缝标题栏、自绘圆角设备下拉浮层、峰值保持渐变电平表、非线性 0–100%–800% 音量滑条与胶囊开关。
- **规避大声后变小声的软件侧诱因**：采集流优先使用 `AudioCategory_Other` + `AUDCLNT_STREAMOPTIONS_RAW`，绕过系统/驱动通讯增强（AGC/AEC），失败时自动回退；输出流同步改用 `AudioCategory_Other`，减少触发 Windows 通信降音。
- **实时电平与系统麦健康提示**：监听时显示渐变电平条与峰值保持游标（含 dB 刻度）；输入卡片右上角零轮询显示系统麦克风百分比与静音警告。
- **完整记忆与体验升级**：记住麦克风 ID、监听音量与噪声门开关；支持键盘与滚轮导航、多屏 DPI 校准；消除启动状态文本闪烁。
- **代码模块化重构**：新增 `com_utils.h`、`audio_pipeline.*`、`ui_metrics.h` 与 `ui_theme.*`，启用 `-Wall -Wextra` 零警告构建，测试扩展至 9 项全通过。
- **协议与仓库更新**：许可证变更为 **MITNC-1.1**（MIT + No Capture License）；新增深色主题头图、信号流架构图与 Issue/PR 模板。

下载 **SidetoneLite.exe** 后直接运行即可，无需安装。建议使用有线耳机。

## English

A lightweight, native, low-overhead microphone sidetone tool for Windows — a single native executable of about **310 KiB** with no Electron, browser, or background service.

### Highlights

- **Dark Studio Hardware UI:** Double-buffered GDI+ vector interface, seamless DWM title bar, custom rounded device popup, peak-hold gradient meter, non-linear 0–100%–800% volume slider, and capsule toggle switch.
- **Bypasses voice APO interference:** Capture prefers `AudioCategory_Other` + `AUDCLNT_STREAMOPTIONS_RAW` to avoid driver/OS AGC & AEC attenuation with automatic fallback; render also uses `AudioCategory_Other` to minimize communications ducking.
- **Live meter & mic health:** Gradient dB input bar with peak hold and tick marks during monitoring, plus a zero-polling header indicator showing Windows mic percentage and mute warnings.
- **Persistence & polish:** Remembers microphone ID, volume, and noise gate; adds keyboard/wheel navigation and per-monitor DPI calibration; removes startup status flicker.
- **Cleaner architecture:** Extracted `com_utils.h`, `audio_pipeline.*`, `ui_metrics.h`, and `ui_theme.*`, enabled `-Wall -Wextra` clean builds, and expanded unit tests to 9 passing checks.
- **License & repository polish:** Switched license to **MITNC-1.1** (MIT + No Capture License); added dark-mode banner, signal-flow diagram, and Issue/PR templates.

Download **SidetoneLite.exe** and run it directly; no installation required. Wired headphones are recommended.
