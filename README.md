<p align="center">
  <img src="docs/images/banner.png" alt="Sidetone Lite banner" width="100%" />
</p>

<p align="center">
  <strong>轻量、原生、低占用的 Windows 麦克风实时耳返工具</strong>
</p>

<p align="center">
  <a href="https://github.com/Fae42/sidetone-lite/actions/workflows/ci.yml"><img src="https://github.com/Fae42/sidetone-lite/actions/workflows/ci.yml/badge.svg" alt="CI" /></a>
  <a href="https://github.com/Fae42/sidetone-lite/releases/latest"><img src="https://img.shields.io/github/v/release/Fae42/sidetone-lite?color=7CE2A7&labelColor=0F1110" alt="Latest Release" /></a>
  <img src="https://img.shields.io/badge/platform-Windows%2010%2F11%20x64-353F38?labelColor=0F1110" alt="Platform" />
  <img src="https://img.shields.io/badge/language-C%2B%2B20%20%7C%20Win32%20%7C%20WASAPI-353F38?labelColor=0F1110" alt="C++20 Win32 WASAPI" />
  <a href="LICENSE"><img src="https://img.shields.io/github/license/Fae42/sidetone-lite?color=7CE2A7&labelColor=0F1110" alt="License" /></a>
</p>

<p align="center">
  <a href="README.en.md">English</a> · 简体中文
</p>

---

选择麦克风，即可在耳机中实时听到自己的声音。没有 Electron、没有浏览器、没有后台服务——只有一个约 **289 KiB** 的原生单文件 exe。

<p align="center">
  <img src="docs/images/window.png" alt="Sidetone Lite 主界面" width="380" />
</p>

## 适合这些场景

- **游戏开黑**：战场再吵，也不用靠喊。
- **直播录制**：开播前，先听清自己。
- **配音练歌**：及时听呼吸、节奏和音量。

## 功能特性

- **原始采集绕过增强**：采集流优先使用 `AudioCategory_Other` + `AUDCLNT_STREAMOPTIONS_RAW`，尽量绕过 Windows 或声卡驱动的通讯 AGC/AEC 自动增益与回声消除；不支持时自动回退为普通 `AudioCategory_Other` 共享流（不使用易触发语音处理的 `GameChat`）。
- **共享低延迟**：事件驱动 WASAPI 共享模式，优先尝试驱动支持的最低周期，失败时自动回退；状态栏直接显示实际周期与“原始”标记。
- **实时电平条**：监听时按对数 dB 曲线显示输入电平，支持正常（薄荷绿）、高电平（琥珀）、削波（珊瑚红）提示；空闲时完全停止定时器，零后台开销。
- **系统麦健康提示**：通过 `IAudioEndpointVolumeCallback` 零轮询监听 Windows 麦克风电平与静音状态，底栏实时显示“系统麦 XX%”，静音时高亮警告。
- **音量与保护**：0–800% 音量可调，带 5 ms 平滑增益变化与无状态软限幅，避免削波和咔哒声。
- **轻量噪声门**：默认关闭，可随时开关，仅压低静音间隙的环境底噪。
- **设置记忆与键盘友好**：自动记住上次麦克风、监听音量与噪声门状态；支持 `Tab` / 方向键 / 空格等标准键盘导航，优化多屏 DPI 切换。
- **清晰状态与轻量化**：设备断开、默认输出变化时立即提示；单文件原生 exe 约 289 KiB，不联网、不录音、无后台驻留。

## 信号流架构

```mermaid
flowchart LR
    MIC["麦克风输入"] --> CAP["WASAPI 共享采集<br/>RAW + AudioCategory_Other"]
    CAP -->|"PCM → Float32"| METER["峰值检测<br/>原子电平表"]
    CAP --> RESAMPLE["时钟漂移校正重采样<br/>StreamConverter"]
    RESAMPLE --> RING["环形缓冲<br/>AudioRingBuffer"]
    RING --> GATE["可选轻量噪声门<br/>NoiseGate"]
    GATE --> GAIN["5 ms 平滑增益<br/>0%–800%"]
    GAIN --> CLIP["无状态软限幅<br/>SoftClip"]
    CLIP -->|"Float32 → PCM"| REN["WASAPI 共享渲染<br/>AudioCategory_Other"]
    REN --> HP["默认输出（耳机）"]
    VOL["IAudioEndpointVolumeCallback"] -.->|"零轮询状态"| UI["Win32 深色界面"]
    METER -.->|"33 ms 监听期采样"| UI
```

## 下载与使用

从 [Releases](https://github.com/Fae42/sidetone-lite/releases/latest) 下载可执行文件，直接运行即可，无需安装。

**请使用耳机，尤其是有线耳机。** 音箱外放可能产生啸叫；蓝牙耳机本身也会增加延迟。

- 启动后选择麦克风，点击“开始监听”；运行时需先停止才能切换输入。
- 100% 是原始增益；超过 100% 会同时放大底噪，过高增益可能产生压缩感。
- 实际端到端延迟还取决于 Windows 音频引擎、驱动和耳机，不等于状态栏显示的周期。
- `Jianting.ini` 保存在 exe 旁，记录设备 ID、监听音量和噪声门开关。目录不可写时仅影响记忆，不影响监听。
- 不支持录音、持续 AI 降噪、虚拟声卡、独占模式或多输出路由。

## 常见问题（Troubleshooting）

### 大声说话后监听声音突然变小声？

本软件内部**没有 AGC（自动增益）**，软限幅也是逐采样无状态的，大喊结束瞬间就会恢复。v1.1.0 起已默认请求 `AUDCLNT_STREAMOPTIONS_RAW` 采集并弃用 `AudioCategory_GameChat`，以减少系统/驱动语音增强干扰。

若仍偶发变小声，建议排查以下三点：

1. **看底栏“系统麦 XX%”**：若数值自己掉了下去，说明是游戏内或第三方语音软件（Discord/KOOK/YY/Steam 等）的 AGC 直接改写了 Windows 麦克风电平。
2. **关闭 Windows 通信降音**：`控制面板 → 声音 → 通信` 选择 **“不执行任何操作”**。
3. **关闭驱动/系统音频增强**：在 Windows 声音设置对应麦克风属性中关闭“音频增强 / 信号增强”，并检查 Realtek Console、G HUB、SteelSeries Sonar 等控制软件里的自动增益或防爆音选项。

## 小、快、省，靠实测说话

| 实测指标 | 结果 | 说明 |
| --- | ---: | --- |
| exe 体积 | 约 289 KiB | 单文件、免安装（v1.1.0 编译产物） |
| 20 分钟监听平均 CPU | 约 0.35% 单核 | 长时间运行依然轻量（v1.0.0 抽测） |
| 工作集 / 私有内存 | 约 31 MiB / 7.7 MiB | 无大型运行时负担 |
| 结束时的线程 / 句柄 | 6 / 330 | 无持续增长 |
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

自动化测试覆盖：

- `AppSettings` 完整读写、缺失键默认值、越界音量钳制与空 ID 保护
- 高倍率重采样（192 kHz → 48 kHz）和跨包边界
- 环形缓冲溢出丢旧帧与静音填充
- 软限幅边界与正常信号保真
- 噪声门开闭与平滑旁通
- `AudioPipeline` 端到端验证：大喊削波后即时恢复、断流重置与欠载重预填、单/双声道混音与静音标记

CI 在每次 push 和 pull request 时执行同样的构建与测试，报告 exe 体积并上传 Windows x64 构建产物。

## 隐私

音频只在本地内存中处理，不联网、不写入录音文件，也不设置开机自启动。配置文件仅保存上次麦克风 ID、监听音量和噪声门开关。

## 项目结构

```text
src/
  com_utils.h          RAII COM、Win32 句柄与 CoTaskMem 封装
  dsp.h / dsp.cpp      格式转换、环形缓冲、重采样、软限幅与噪声门
  audio_pipeline.*     可独立单测的实时音频处理管线
  audio_engine.*       WASAPI RAW 共享流、设备枚举与系统麦健康监测
  settings.*           INI 配置读写（设备 ID、音量、噪声门）
  app_window.*         原生 Win32 深色界面、电平条与设备通知
  main.cpp             入口与 DPI 初始化
tests/                 无第三方框架的自动化测试
docs/                  设计说明、头图与界面截图、Release 说明
build.ps1 / test.ps1   构建与测试脚本
.github/               CI 工作流与 Issue/PR 模板
```

## 贡献

欢迎提交 issue 或 pull request。开始修改前请阅读 [贡献说明](CONTRIBUTING.md)，并确保 `./build.ps1` 和 `./test.ps1` 均通过。

## 许可证

[MIT](LICENSE)
