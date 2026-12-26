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

选择麦克风，即可在耳机中实时听清自己的声音——适合游戏开黑、直播与配音练歌。

<p align="center">
  <img src="docs/images/window.png" alt="Sidetone Lite 主界面" width="380" />
</p>

## 特性

- **极致轻量单文件**：仅约 **86.5 KiB** 原生 exe（无壳压缩），无浏览器内核与后台服务，纯本地运行、不联网、不录音。
- **共享低延迟 RAW 采集**：基于事件驱动 WASAPI 共享模式，优先采用原始（RAW）采集以减少系统/驱动自动增益干预。
- **0–800% 推子与 LED 电平表**：前半段精细控制 0–100%、后半段支持增益放大，双击或点击 `100%` 一键归位，搭配软限幅与 14 段门控后 LED 电平表。
- **可调阈值噪声门**：滤除底噪、直流偏置与低频轰鸣；悬停“噪声门”键帽滚轮即可在 `-60 ~ -24 dB` 之间实时微调。
- **自动记忆与热插拔提示**：记住上次麦克风、音量与噪声门设置，支持键盘导航，设备断开或切换输出时即时提示。

## 下载与使用

- 从 [Releases](https://github.com/Fae42/sidetone-lite/releases/latest) 下载 exe 直接运行，免安装；建议使用有线耳机以避免外放啸叫或蓝牙延迟。
- 悬停在“噪声门”键帽上滚动滚轮（或焦点选中后按 `←`/`→`）可调节门限；配置自动保存在同目录的 `Jianting.ini`。
- 运行时需先停止再切换麦克风；不支持录音、虚拟声卡或独占模式。

## 从源码构建

需要 Windows 10/11 x64、支持 C++20 的 MinGW-w64 `g++`（或放置于 `tools/w64devkit`）与 PowerShell：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File ./build.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File ./test.ps1
```

欢迎提交 issue 或 PR，详情请参阅 [CONTRIBUTING.md](CONTRIBUTING.md)。

## 许可证

[MITNC-1.1](LICENSE)（MIT + No Capture License，Source-Available，非 OSI 开源协议）。
