<p align="center">
  <img src="docs/images/banner.png" alt="Sidetone Lite banner" width="100%" />
</p>

<p align="center">
  <strong>轻量、原生、低占用的 Windows 麦克风实时耳返工具</strong>
</p>

<p align="center">
  <a href="https://github.com/Fae42/sidetone-lite/actions/workflows/ci.yml"><img src="https://github.com/Fae42/sidetone-lite/actions/workflows/ci.yml/badge.svg" alt="CI" /></a>
  <a href="https://github.com/Fae42/sidetone-lite/releases/latest"><img src="https://img.shields.io/github/v/release/Fae42/sidetone-lite?color=FF5722&labelColor=161618" alt="Latest Release" /></a>
  <img src="https://img.shields.io/badge/platform-Windows%2010%2F11%20x64-2A2A30?labelColor=161618" alt="Platform" />
  <img src="https://img.shields.io/badge/language-C%2B%2B20%20%7C%20Win32%20%7C%20WASAPI-2A2A30?labelColor=161618" alt="C++20 Win32 WASAPI" />
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MITNC--1.1-FF5722?labelColor=161618" alt="License" /></a>
</p>

<p align="center">
  <a href="README.en.md">English</a> · 简体中文
</p>

---

选择麦克风，即可在耳机中实时听到自己的声音。没有 Electron、没有浏览器、没有后台服务——只有一个仅 **86.5 KiB**（88,576 字节、无壳压缩）的原生单文件 exe。

<p align="center">
  <img src="docs/images/window.png" alt="Sidetone Lite 主界面" width="380" />
</p>

## 适合这些场景

- **游戏开黑**：战场再吵，也不用靠喊。
- **直播录制**：开播前，先听清自己。
- **配音练歌**：及时听呼吸、节奏和音量。

## 功能特性

- **工业极简硬件自绘界面**：哑光工业石墨灰 + 极简纯白 + 信号橙 `#FF5722` 配色（`392×286` 紧凑窗口），双缓冲 + GDI+ 全抗锯齿矢量绘制与 DWM 无缝标题栏；包含凹陷增益显示舱、自绘圆角设备选择器（深色下拉浮层）、17 刻度精密机械推子与 60 fps 三次缓动机械 LED 拨动开关。
- **原始采集绕过增强**：采集流优先使用 `AudioCategory_Other` + `AUDCLNT_STREAMOPTIONS_RAW`，尽量绕过 Windows 或声卡驱动的通讯 AGC/AEC 自动增益与回声消除；不支持时自动回退为普通 `AudioCategory_Other` 共享流（不使用易触发语音处理的 `GameChat`）。
- **共享低延迟**：事件驱动 WASAPI 共享模式，优先尝试驱动支持的最低周期，失败时自动回退。
- **14 段门控后 LED 电平表**：在噪声门之后、增益放大之前采样的 14 段硬件 LED 电平表（带峰值保持），高增益下不虚顶、噪声门闭合时干净归零；空闲时完全停止定时器，零后台开销。
- **系统麦健康提示**：通过 `IAudioEndpointVolumeCallback` 零轮询监听 Windows 麦克风电平与静音状态，显示舱右上角实时呈现周期、`RAW` 标记与系统麦百分比，静音时橙色高亮提醒。
- **非线性音量与保护**：0–800% 人体工学推子（左半段精细调节 `0%–100%`，右半段 `100%–800%` 增益放大），中心 `100%` 轻吸附、双击或点击归位；带 5 ms 平滑增益变化与无状态软限幅，避免削波和咔哒声。
- **面向 RAW 麦的专业级噪声门**：100 Hz 侧链高通滤波（滤除直流偏置、50/60 Hz 工频哼声与风扇低频轰鸣）、3/25 ms RMS 包络检波（免疫单采样毛刺）、双阈值滞回（默认 `-50 / -56 dBFS`，兼顾轻声说话与干净关门）、140 ms 保持时间、4/180 ms VCA 平滑斜坡及 20 Hz 每声道输出去直流滤波（无开关噗声）；悬停键帽滚轮或键盘左右键可实时调节阈值（`-60` 至 `-24 dB`，步进 `2 dB`）并自动记忆。
- **设置记忆与键盘友好**：自动记住上次麦克风、监听音量、噪声门开关与阈值；支持 `Tab` / 方向键 / 滚轮 / 空格等键盘与鼠标导航，优化多屏 DPI 切换。
- **极致轻量与零依赖**：纯原生 C++20 + Win32 `_beginthreadex`、`-fno-exceptions -fno-rtti` 与轻量 `noexcept_runtime.cpp`，单文件仅 **86.5 KiB**（无壳压缩，仅依赖 8 个 Windows 系统 DLL），不联网、不录音、无后台驻留。

## 信号流架构

```mermaid
flowchart LR
    MIC["麦克风输入"] --> CAP["WASAPI 共享采集<br/>RAW + AudioCategory_Other"]
    CAP --> RESAMPLE["时钟漂移校正重采样<br/>StreamConverter"]
    RESAMPLE --> RING["环形缓冲<br/>AudioRingBuffer"]
    RING --> GATE["RAW 噪声门<br/>100Hz HPF · RMS · 20Hz DC"]
    GATE -->|"门控后 / 增益前"| METER["14 段 LED 电平表<br/>峰值保持"]
    GATE --> GAIN["5 ms 平滑增益<br/>0%–800%"]
    GAIN --> CLIP["无状态软限幅<br/>SoftClip"]
    CLIP -->|"Float32 → PCM"| REN["WASAPI 共享渲染<br/>AudioCategory_Other"]
    REN --> HP["默认输出（耳机）"]
    VOL["IAudioEndpointVolumeCallback"] -.->|"零轮询状态"| UI["Win32 工业极简界面"]
    METER -.->|"33 ms 监听期采样"| UI
```

## 下载与使用

从 [Releases](https://github.com/Fae42/sidetone-lite/releases/latest) 下载可执行文件，直接运行即可，无需安装。

**请使用耳机，尤其是有线耳机。** 音箱外放可能产生啸叫；蓝牙耳机本身也会增加延迟。

- 启动后选择麦克风，点击“开始监听”；运行时需先停止才能切换输入。
- 100% 是原始增益；超过 100% 会同时放大底噪，过高增益可能产生压缩感。
- 鼠标悬停在“噪声门”键帽上滚动滚轮（或焦点选中后按 `←`/`→`）可在 `-60 dB` 到 `-24 dB` 之间微调门限。
- 实际端到端延迟还取决于 Windows 音频引擎、驱动和耳机，不等于状态栏显示的周期。
- `Jianting.ini` 保存在 exe 旁，记录设备 ID、监听音量、噪声门开关与门限（`GateThresholdDb`）。目录不可写时仅影响记忆，不影响监听。
- 不支持录音、持续 AI 降噪、虚拟声卡、独占模式或多输出路由。

## 小、快、省，靠实测说话

| 实测指标 | 结果 | 说明 |
| --- | ---: | --- |
| exe 体积 | **86.5 KiB**（88,576 B） | 单文件、无壳压缩，仅依赖 8 个 Windows 系统 DLL |
| 工作集 / 私有内存 | 约 18.9 MiB / 5.4 MiB | 纯原生 C++20 + Win32，无大型运行时负担 |
| 进程线程数 | 6 | 空闲时零动画/电平定时器唤醒 |
| 20 分钟监听平均 CPU | 约 0.35% 单核 | 长时间运行依然轻量（v1.0.0 抽测） |
| 60 秒低周期平均 CPU | 约 0.42% 单核 | 低延迟不等于高占用 |

测试环境：HyperX Cloud III、10 ms 内部缓冲、100% 增益、WASAPI 共享模式。数据来自本机抽测，仅作量级参考，不是跨硬件基准或性能保证。

## 从源码构建与测试

要求：Windows 10/11 x64、MinGW-w64 `g++`（支持 C++20）、Windows PowerShell 5.1 或 PowerShell 7+。若 PATH 中没有 `g++`，脚本会自动尝试项目内的 `tools/w64devkit/bin/g++.exe`。

```powershell
# 构建（启用 -Wall -Wextra，输出 dist/Jianting.exe）
powershell -NoProfile -ExecutionPolicy Bypass -File ./build.ps1

# 测试（在控制台中运行，无需真实麦克风）
powershell -NoProfile -ExecutionPolicy Bypass -File ./test.ps1
```

自动化测试覆盖（13 项）：

- `AppSettings` 完整读写、缺失键默认值、负值 `GateThresholdDb`（`-60..-24`）与越界音量钳制及空 ID 保护
- 高倍率重采样（192 kHz → 48 kHz）和跨包边界
- 环形缓冲溢出丢旧帧与静音填充
- 软限幅边界与正常信号保真
- 噪声门开闭与平滑旁通、RAW 直流偏置与 30 Hz 低频轰鸣抑制、孤立单采样毛刺免疫、双阈值滞回与 140 ms 保持及动态调阈
- `AudioPipeline` 端到端验证：大喊削波后即时恢复、门控后/增益前电平表峰值、断流重置与欠载重预填、单/双声道混音与静音标记
- UI 映射工具：非线性音量滑条往返与中心 `100%` 吸附、对数 dB 电平表边界与 `EaseOutCubic` 缓动曲线

CI 在每次 push 和 pull request 时执行同样的构建与测试，报告 exe 体积并上传 Windows x64 构建产物。

## 隐私

音频只在本地内存中处理，不联网、不写入录音文件，也不设置开机自启动。配置文件仅保存上次麦克风 ID、监听音量、噪声门开关与阈值。

## 项目结构

```text
src/
  com_utils.h          RAII COM、Win32 句柄与 CoTaskMem 封装
  dsp.h / dsp.cpp      格式转换、环形缓冲、重采样、软限幅与 RAW 噪声门
  audio_pipeline.*     可独立单测的实时音频处理管线（含门控后峰值采样）
  audio_engine.*       Win32 线程、WASAPI RAW 共享流、设备枚举与系统麦健康监测
  settings.*           INI 配置读写（设备 ID、音量、噪声门与阈值）
  app_window.*         双缓冲 GDI+ 工业极简界面、14 段电平表、60 fps 开关动画与浮层
  ui_metrics.h         非线性推子、dB 电平表与 EaseOutCubic 缓动映射
  ui_theme.*           工业石墨色板常量与 GDI+ 矢量绘图/图标原语
  noexcept_runtime.cpp -fno-exceptions 轻量 new/delete 与异常桩（零 libstdc++ 膨胀）
  main.cpp             入口与 DPI 初始化
tests/                 无第三方框架的自动化测试（13 项）
docs/                  设计说明、头图与界面截图、Release 说明
build.ps1 / test.ps1   构建与测试脚本
.github/               CI 工作流与 Issue/PR 模板
```

## 贡献

欢迎提交 issue 或 pull request。开始修改前请阅读 [贡献说明](CONTRIBUTING.md)，并确保 `./build.ps1` 和 `./test.ps1` 均通过。

## 许可证

[MITNC-1.1](LICENSE)（MIT + No Capture License，Source-Available，非 OSI 开源协议）。
