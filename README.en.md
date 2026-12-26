<p align="center">
  <img src="docs/images/banner.png" alt="Sidetone Lite banner" width="100%" />
</p>

<p align="center">
  <strong>A lightweight, native, low-overhead Windows microphone sidetone tool</strong>
</p>

<p align="center">
  <a href="https://github.com/Fae42/sidetone-lite/actions/workflows/ci.yml"><img src="https://github.com/Fae42/sidetone-lite/actions/workflows/ci.yml/badge.svg" alt="CI" /></a>
  <a href="https://github.com/Fae42/sidetone-lite/releases/latest"><img src="https://img.shields.io/github/v/release/Fae42/sidetone-lite?color=FF5722&labelColor=161618" alt="Latest Release" /></a>
  <img src="https://img.shields.io/badge/platform-Windows%2010%2F11%20x64-2A2A30?labelColor=161618" alt="Platform" />
  <img src="https://img.shields.io/badge/language-C%2B%2B20%20%7C%20Win32%20%7C%20WASAPI-2A2A30?labelColor=161618" alt="C++20 Win32 WASAPI" />
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MITNC--1.1-FF5722?labelColor=161618" alt="License" /></a>
</p>

<p align="center">
  English · <a href="README.md">简体中文</a>
</p>

---

Pick a microphone and hear yourself in real time through your headphones — built for gaming, streaming, and voice practice.

<p align="center">
  <img src="docs/images/window.png" alt="Sidetone Lite main window" width="380" />
</p>

## Features

- **Single native executable (~86.5 KiB):** Zero packers, no browser runtime or background service, completely offline with no recording.
- **Low-latency shared WASAPI:** Event-driven shared audio that prefers RAW capture to reduce OS/driver AGC interference.
- **0–800% ergonomic fader & LED meter:** Fine `0–100%` control plus boost range, double-click or click `100%` to reset, soft limiting, and a 14-segment post-gate LED meter.
- **Tunable noise gate:** Filters DC offset and low-frequency rumble; scroll over the Noise Gate button to adjust `-60 ~ -24 dB` on the fly.
- **Settings persistence & device alerts:** Remembers microphone, volume, and gate settings with keyboard navigation and clear disconnect alerts.

## Download & Usage

- Download the exe from [Releases](https://github.com/Fae42/sidetone-lite/releases/latest) and run it directly — no installation required. Wired headphones are recommended.
- Scroll over the Noise Gate button (or press `←`/`→` when focused) to tune the threshold; settings are saved to `Jianting.ini` beside the executable.
- Stop monitoring before switching microphones. No recording, virtual audio devices, or exclusive mode.

## Build & Test

Requires Windows 10/11 x64, MinGW-w64 `g++` (C++20, or `tools/w64devkit`), and PowerShell:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File ./build.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File ./test.ps1
```

Contributions are welcome — see [CONTRIBUTING.md](CONTRIBUTING.md).

## License

[MITNC-1.1](LICENSE) (MIT + No Capture License — source-available, not an OSI-approved open-source license).
