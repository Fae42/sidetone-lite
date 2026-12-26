# Changelog

本项目采用 [Keep a Changelog](https://keepachangelog.com/zh-CN/1.1.0/) 的简要格式，版本号遵循语义化版本。

## [1.1.0] - 2026-12-27

### 新增

- 采集流优先请求 `AudioCategory_Other` + `AUDCLNT_STREAMOPTIONS_RAW`，绕过系统/驱动语音增强 APO（AGC/AEC），不支持时自动回退
- 全新工业极简哑光石墨灰 + 纯白 + 信号橙 `#FF5722` 双缓冲 GDI+ 自绘界面（`392×286`、DWM 无缝标题栏、凹陷增益显示舱、14 段门控后峰值保持 LED 电平表、17 刻度精密机械推子、60 fps 三次缓动机械 LED 拨动开关与深色设备下拉浮层）
- 面向 RAW 采集的专业级 `NoiseGate`：100 Hz 侧链高通滤波、3/25 ms RMS 包络检波、双阈值滞回（默认 `-50 / -56 dBFS`）、140 ms 保持、4/180 ms VCA 平滑斜坡与每声道 20 Hz 输出去直流滤波；支持在“噪声门”键帽上滚轮或方向键微调阈值（`-60` 至 `-24 dB`，步进 `2 dB`）
- 基于 `IAudioEndpointVolumeCallback` 的零轮询系统麦克风电平/静音提醒
- 持久化监听音量、噪声门开关与门限（`GateThresholdDb`，向后兼容旧 `Jianting.ini`）
- 抽取 `src/com_utils.h`、`src/audio_pipeline.*`、`src/ui_metrics.h`、`src/ui_theme.*` 与 `src/noexcept_runtime.cpp`
- 扩展自动化测试至 13 项（覆盖 `AppSettings` 负值门限持久化、RAW 直流/30 Hz 抑制、毛刺免疫、双阈值滞回与保持、门控后峰值采样、大喊恢复与 `EaseOutCubic` 缓动）
- 全新工业极简头图、信号橙徽章、信号流 Mermaid 图与 Issue/PR 模板

### 变更

- 许可证从 MIT 更换为 **MIT + No Capture License (`MITNC-1.1`)**（Source-Available，非 OSI 开源协议）

### 改进

- 原生单文件极限瘦身至 **86.5 KiB**（88,576 字节，无壳压缩，仍仅依赖 8 个 Windows 系统 DLL）：采用 Win32 `_beginthreadex` + 事件同步、`-fno-exceptions -fno-rtti`、`-D_GLIBCXX_ASSERTIONS`、`noexcept_runtime.cpp` 与 MSVCRT `_snwprintf`，工作集约 18.9 MiB / 私有内存约 5.4 MiB / 6 线程
- 输出流同步改为 `AudioCategory_Other`，减少触发 Windows 通信降音的概率
- `AudioEngine::Start` 同步返回初始运行状态文本，消除启动时状态栏闪烁
- 支持完整键盘导航与多屏 DPI 初始化校准
- 构建与测试脚本启用 `-Wall -Wextra` 零警告检查并输出可执行文件体积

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
