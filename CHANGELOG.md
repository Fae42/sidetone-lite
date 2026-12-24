# Changelog

本项目采用 [Keep a Changelog](https://keepachangelog.com/zh-CN/1.1.0/) 的简要格式，版本号遵循语义化版本。

## [1.1.0] - 2026-12-25

### 新增

- 采集流优先请求 `AudioCategory_Other` + `AUDCLNT_STREAMOPTIONS_RAW`，绕过系统/驱动语音增强 APO（AGC/AEC），不支持时自动回退
- 监听期间的实时输入电平条（对数 dB 映射、平滑衰减与削波颜色提示）
- 基于 `IAudioEndpointVolumeCallback` 的零轮询系统麦克风电平/静音底栏提示
- 持久化监听音量与轻量噪声门状态（向后兼容旧 `Jianting.ini`）
- 抽取 `src/com_utils.h`（RAII 封装）与 `src/audio_pipeline.*`（可单测实时音频管线）
- 扩展 `AudioPipeline` 与 `AppSettings` 自动化测试（含大喊削波后立即恢复的回归测试）
- GitHub 头图、徽章、信号流 Mermaid 图、常见问题排查指南与 Issue/PR 模板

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
