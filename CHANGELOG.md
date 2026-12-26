# Changelog

本项目采用 [Keep a Changelog](https://keepachangelog.com/zh-CN/1.1.0/) 的简要格式，版本号遵循语义化版本。

## [1.1.0] - 2026-12-25

### 新增

- 采集流优先请求 `AudioCategory_Other` + `AUDCLNT_STREAMOPTIONS_RAW`，绕过系统/驱动语音增强 APO（AGC/AEC），不支持时自动回退
- 全新深色桌面声卡风格双缓冲 GDI+ 自绘界面（无缝标题栏、自绘圆角设备浮层、峰值保持渐变电平表、非线性 0–100%–800% 音量滑条与胶囊开关）
- 基于 `IAudioEndpointVolumeCallback` 的零轮询系统麦克风电平/静音提醒
- 持久化监听音量与轻量噪声门状态（向后兼容旧 `Jianting.ini`）
- 抽取 `src/com_utils.h`（RAII 封装）、`src/audio_pipeline.*`（可单测实时音频管线）、`src/ui_metrics.h` 与 `src/ui_theme.*`
- 扩展 `AudioPipeline`、`AppSettings` 与 `ui_metrics` 自动化测试（含大喊削波后立即恢复的回归测试）
- GitHub 头图、徽章、信号流 Mermaid 图与 Issue/PR 模板

### 变更

- 许可证从 MIT 更换为 **MIT + No Capture License (`MITNC-1.1`)**（Source-Available，非 OSI 开源协议）

### 改进

- 输出流同步改为 `AudioCategory_Other`，减少触发 Windows 通信降音的概率
- `AudioEngine::Start` 同步返回初始运行状态文本，消除启动时状态栏闪烁
- 支持 `IsDialogMessageW` 键盘导航并完善多屏 DPI 初始化校准
- 构建与测试脚本启用 `-Wall -Wextra` 并输出可执行文件体积

## [1.0.0] - 2026-11-01

### 新增

- 原生 Windows 麦克风耳返与输入设备选择
- WASAPI 共享音频及 IAudioClient3 最低周期尝试与回退
- 0–800% 音量、平滑增益和软限幅
- 可开关噪声门
- 设备变化提示和上次麦克风记忆
- 深色轻量界面及单文件 exe
- DSP 与 INI 自动化测试
- Windows 构建、测试和 CI 配置
