<p align="center">
  <img src="docs/images/banner.png" alt="Sidetone Lite banner" width="100%" />
</p>

<p align="center">
  <strong>A lightweight, native, low-overhead Windows microphone sidetone tool</strong>
</p>

<p align="center">
  <a href="https://github.com/Fae42/sidetone-lite/actions/workflows/ci.yml"><img src="https://github.com/Fae42/sidetone-lite/actions/workflows/ci.yml/badge.svg" alt="CI" /></a>
  <a href="https://github.com/Fae42/sidetone-lite/releases/latest"><img src="https://img.shields.io/github/v/release/Fae42/sidetone-lite?color=7CE2A7&labelColor=0F1110" alt="Latest Release" /></a>
  <img src="https://img.shields.io/badge/platform-Windows%2010%2F11%20x64-353F38?labelColor=0F1110" alt="Platform" />
  <img src="https://img.shields.io/badge/language-C%2B%2B20%20%7C%20Win32%20%7C%20WASAPI-353F38?labelColor=0F1110" alt="C++20 Win32 WASAPI" />
  <a href="LICENSE"><img src="https://img.shields.io/github/license/Fae42/sidetone-lite?color=7CE2A7&labelColor=0F1110" alt="License" /></a>
</p>

<p align="center">
  English · <a href="README.md">简体中文</a>
</p>

---

Select a microphone and hear yourself in real time through your headphones. No Electron, no browser, no background service — just a single native executable of about **289 KiB**.

<p align="center">
  <img src="docs/images/window.png" alt="Sidetone Lite main window" width="380" />
</p>

## Where it fits

- **Gaming:** Hear yourself clearly without shouting.
- **Streaming:** Check your voice before going live.
- **Voice practice:** Monitor breathing, rhythm, and level in real time.

## Features

- **Raw capture bypass:** Requests `AudioCategory_Other` + `AUDCLNT_STREAMOPTIONS_RAW` first to bypass OS/driver voice APOs (AGC/AEC), gracefully falling back to standard `AudioCategory_Other` shared mode when unsupported (never using `GameChat`).
- **Low-latency shared WASAPI:** Event-driven shared audio that attempts the lowest driver-supported period first with automatic fallback; the status bar shows the accepted period and whether raw mode is active.
- **Live input level meter:** Logarithmic dB bar during monitoring with mint (normal), amber (hot), and coral (clipping) states; timer stops completely when idle for zero overhead.
- **System mic health indicator:** Zero-polling `IAudioEndpointVolumeCallback` displays the live Windows microphone level in the footer and highlights mute warnings in real time.
- **Volume & protection:** Adjustable 0–800% volume with 5 ms smoothed gain ramping and stateless soft clipping.
- **Lightweight noise gate:** Disabled by default, toggleable on the fly to attenuate background noise between phrases.
- **Full settings persistence & keyboard navigation:** Remembers your microphone, volume, and noise-gate preference; supports `Tab` / arrow / `Space` navigation and improved per-monitor DPI handling.
- **Single-file & private:** Around 289 KiB native executable with clear device-change alerts, no network access, no recording, and no resident service.

## Signal Pipeline

```mermaid
flowchart LR
    MIC["Microphone Input"] --> CAP["WASAPI Shared Capture<br/>RAW + AudioCategory_Other"]
    CAP -->|"PCM → Float32"| METER["Peak Detector<br/>Atomic Meter"]
    CAP --> RESAMPLE["Drift-Compensating Resampler<br/>StreamConverter"]
    RESAMPLE --> RING["Ring Buffer<br/>AudioRingBuffer"]
    RING --> GATE["Optional Noise Gate<br/>NoiseGate"]
    GATE --> GAIN["5 ms Smoothed Gain<br/>0%–800%"]
    GAIN --> CLIP["Stateless Soft Clip<br/>SoftClip"]
    CLIP -->|"Float32 → PCM"| REN["WASAPI Shared Render<br/>AudioCategory_Other"]
    REN --> HP["Default Output (Headphones)"]
    VOL["IAudioEndpointVolumeCallback"] -.->|"Zero-polling health"| UI["Native Win32 Dark UI"]
    METER -.->|"33 ms active timer"| UI
```

## Download & Usage

Download the latest executable from [Releases](https://github.com/Fae42/sidetone-lite/releases/latest) and run it directly — no installation required.

**Use headphones, preferably wired ones.** Speakers can cause feedback, while Bluetooth audio adds latency of its own.

- Select a microphone and click Start. Stop monitoring before switching input devices.
- 100% represents unity gain. Higher values also amplify the noise floor, and excessive gain may sound compressed.
- Real end-to-end latency depends on the Windows audio engine, drivers, and headphones, not just the period shown in the status bar.
- `Jianting.ini` is stored next to the executable and records the device ID, volume, and noise-gate state. If the directory is read-only, monitoring still works without persistence.
- No recording, continuous AI denoising, virtual audio device, exclusive mode, or multi-output routing.

## Troubleshooting

### Monitoring suddenly gets quiet after shouting?

Sidetone Lite has **no internal AGC** and its soft clipper is completely stateless, so peaks recover immediately. Starting in v1.1.0, capture prefers `AUDCLNT_STREAMOPTIONS_RAW` and avoids `AudioCategory_GameChat` to minimize driver/OS voice processing interference.

If your mic still gets turned down:

1. **Check the footer mic percentage:** If `系统麦 XX%` drops on its own, a game or voice app (Discord, Steam, etc.) is lowering the Windows microphone level via its own AGC.
2. **Disable Windows communications ducking:** `Control Panel → Sound → Communications` → select **Do nothing**.
3. **Disable audio enhancements:** Turn off OS "Audio Enhancements" for your microphone and check AGC / anti-clipping features in vendor utilities (Realtek Console, G HUB, SteelSeries Sonar, etc.).

## Small, fast, and measurably lightweight

| Measured metric | Result | Notes |
| --- | ---: | --- |
| Executable size | About 289 KiB | Single file, no installation (v1.1.0 build) |
| Average CPU over 20 minutes | About 0.35% of one core | Measured during extended monitoring (v1.0.0) |
| Working set / private memory | About 31 MiB / 7.7 MiB | No heavyweight runtime |
| Threads / handles at completion | 6 / 330 | No sustained growth |
| Average CPU over 60 seconds at low period | About 0.42% of one core | Low latency without high overhead |

Test setup: HyperX Cloud III, 10 ms internal buffering, 100% gain, shared WASAPI. Local development measurements are order-of-magnitude references rather than cross-hardware guarantees.

## Build & Test from Source

Requirements: Windows 10/11 x64, MinGW-w64 `g++` (C++20), and Windows PowerShell 5.1 or PowerShell 7+. If `g++` is not on `PATH`, the scripts fall back to `tools/w64devkit/bin/g++.exe`.

```powershell
# Build with -Wall -Wextra (outputs dist/Jianting.exe)
powershell -NoProfile -ExecutionPolicy Bypass -File ./build.ps1

# Run unit tests in the console (no real microphone required)
powershell -NoProfile -ExecutionPolicy Bypass -File ./test.ps1
```

Test coverage includes:

- `AppSettings` round trip, missing-key defaults, volume clamping, and empty-ID protection
- High-ratio resampling (192 kHz → 48 kHz) across packet boundaries
- Ring-buffer overflow dropping and silence padding
- Soft-clip boundaries and normal-signal transparency
- Noise-gate open/close/bypass transitions
- End-to-end `AudioPipeline` checks: recovery after extreme loud shout, discontinuity reset & underrun re-priming, mono/stereo mixing, and silent-packet metering

CI runs the same build and tests on every push and pull request, reports the binary size, and uploads the Windows x64 executable.

## Privacy

Audio is processed strictly in local memory. There is no network access, no recording to disk, and no startup registration. Only your last microphone ID, volume, and noise-gate setting are saved locally.

## Project Layout

```text
src/
  com_utils.h          RAII COM, Win32 handle, and CoTaskMem wrappers
  dsp.h / dsp.cpp      PCM conversion, ring buffer, resampler, soft clip, noise gate
  audio_pipeline.*     Testable real-time audio processing pipeline
  audio_engine.*       WASAPI raw shared streams, device enumeration, mic health watcher
  settings.*           INI persistence (device ID, volume, noise gate)
  app_window.*         Native Win32 dark UI, level meter, device notifications
  main.cpp             Entry point and DPI awareness
tests/                 Zero-dependency automated unit tests
docs/                  Design notes, banner, screenshots, and release notes
build.ps1 / test.ps1   Build and test scripts
.github/               CI workflow and Issue/PR templates
```

## Contributing

Issues and pull requests are welcome. Please read [CONTRIBUTING.md](CONTRIBUTING.md) before making changes and ensure both `./build.ps1` and `./test.ps1` pass.

## License

[MIT](LICENSE)
