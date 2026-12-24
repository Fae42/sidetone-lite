# Sidetone Lite v1.1.0

## 中文

一个轻量、原生、低占用的 Windows 麦克风耳返工具。单文件 exe 约 **289 KiB**，无 Electron、浏览器或后台服务。

### 主要更新

- **规避大声后变小声的软件侧诱因**：采集流优先使用 `AudioCategory_Other` + `AUDCLNT_STREAMOPTIONS_RAW`，绕过系统/驱动通讯增强（AGC/AEC），失败时自动回退；输出流同步改用 `AudioCategory_Other`，减少触发 Windows 通信降音。
- **实时电平条与系统麦健康提示**：监听时显示对数 dB 电平条（支持高电平/削波高亮）；底栏零轮询实时显示系统麦克风百分比与静音警告。
- **完整记忆与体验升级**：记住麦克风 ID、监听音量与噪声门开关；支持键盘导航与多屏 DPI 校准；消除启动状态文本闪烁。
- **代码模块化重构**：新增 `com_utils.h` 与可单测的 `audio_pipeline.*`，启用 `-Wall -Wextra` 零警告构建，测试扩展至 8 项全通过。
- **GitHub 仓库美化**：新增深色主题头图、信号流架构图、常见问题排查指南与 Issue/PR 模板。

下载 **SidetoneLite.exe** 后直接运行即可，无需安装。建议使用有线耳机。

## English

A lightweight, native, low-overhead microphone sidetone tool for Windows — a single native executable of about **289 KiB** with no Electron, browser, or background service.

### Highlights

- **Bypasses voice APO interference:** Capture prefers `AudioCategory_Other` + `AUDCLNT_STREAMOPTIONS_RAW` to avoid driver/OS AGC & AEC attenuation with automatic fallback; render also uses `AudioCategory_Other` to minimize communications ducking.
- **Live level meter & mic health:** Logarithmic dB input bar with hot/clip highlighting during monitoring, plus a zero-polling footer showing Windows mic percentage and mute warnings.
- **Persistence & polish:** Remembers microphone ID, volume, and noise gate; adds keyboard navigation and per-monitor DPI calibration; removes startup status flicker.
- **Cleaner architecture:** Extracted `com_utils.h` and testable `audio_pipeline.*`, enabled `-Wall -Wextra` clean builds, and expanded unit tests to 8 passing checks.
- **Repository polish:** Added dark-mode banner, signal-flow diagram, troubleshooting guide, and Issue/PR templates.

Download **SidetoneLite.exe** and run it directly; no installation required. Wired headphones are recommended.
