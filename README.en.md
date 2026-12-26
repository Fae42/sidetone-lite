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

Select a microphone and hear yourself in real time through your headphones. No Electron, no browser, no background service — just a single native executable of **86.5 KiB** (88,576 bytes, zero packers).

<p align="center">
  <img src="docs/images/window.png" alt="Sidetone Lite main window" width="380" />
</p>

## Where it fits

- **Gaming:** Hear yourself clearly without shouting.
- **Streaming:** Check your voice before going live.
- **Voice practice:** Monitor breathing, rhythm, and level in real time.

## Features

- **Minimalist Industrial Hardware UI:** Matte industrial graphite, stark white, and signal orange (`#FF5722`) palette (`392×286` compact chassis), double-buffered anti-aliased GDI+ vector rendering, seamless DWM title bar, recessed gain display bay, custom rounded dropdown popup, 17-tick machined horizontal fader, and 60 fps cubic-eased mechanical LED slide switch.
- **Raw capture bypass:** Requests `AudioCategory_Other` + `AUDCLNT_STREAMOPTIONS_RAW` first to bypass OS/driver voice APOs (AGC/AEC), gracefully falling back to standard `AudioCategory_Other` shared mode when unsupported (never using `GameChat`).
- **Low-latency shared WASAPI:** Event-driven shared audio that attempts the lowest driver-supported period first with automatic fallback.
- **14-segment post-gate LED meter:** Measured after the noise gate and before gain boost so high boost levels never pin the meter and silence drops cleanly to zero, with peak hold and zero idle timer wakeups.
- **System mic health indicator:** Zero-polling `IAudioEndpointVolumeCallback` shows stream period, `RAW` status, and Windows microphone level in the display bay, highlighting mute warnings in signal orange.
- **Ergonomic volume & protection:** Non-linear 0–800% fader (fine `0%–100%` on the left half, `100%–800%` boost on the right half) with unity center snap, double-click/label reset to `100%`, 5 ms smoothed gain ramping, and stateless soft clipping.
- **Studio-grade RAW-mic noise gate:** 100 Hz sidechain HPF (strips DC offset, 50/60 Hz mains hum, and fan rumble), 3/25 ms RMS envelope follower (immune to isolated sample spikes), dual-threshold Schmitt hysteresis (default `-50 / -56 dBFS`), 140 ms hold, 4/180 ms VCA smooth ramp, and per-channel 20 Hz output DC blocker (pop-free open/close). Scroll over the Noise Gate keycap (or press `Left`/`Right` when focused) to tune the threshold from `-60` to `-24 dB` in `2 dB` steps with automatic INI persistence.
- **Full settings persistence & keyboard navigation:** Remembers your microphone, volume, noise-gate state, and threshold; supports `Tab` / arrow / wheel / `Space` navigation and per-monitor DPI scaling.
- **Ultra-lean native binary:** Pure C++20 + Win32 `_beginthreadex`, `-fno-exceptions -fno-rtti`, and a minimal `noexcept_runtime.cpp` produce an **86.5 KiB** single-file executable (zero packers, exact 8 Windows system DLLs), with no network access, no recording, and no background service.

## Signal Pipeline

```mermaid
flowchart LR
    MIC["Microphone Input"] --> CAP["WASAPI Shared Capture<br/>RAW + AudioCategory_Other"]
    CAP --> RESAMPLE["Drift-Compensating Resampler<br/>StreamConverter"]
    RESAMPLE --> RING["Ring Buffer<br/>AudioRingBuffer"]
    RING --> GATE["RAW Noise Gate<br/>100Hz HPF · RMS · 20Hz DC"]
    GATE -->|"Post-gate / Pre-gain"| METER["14-Seg LED Meter<br/>Peak Hold"]
    GATE --> GAIN["5 ms Smoothed Gain<br/>0%–800%"]
    GAIN --> CLIP["Stateless Soft Clip<br/>SoftClip"]
    CLIP -->|"Float32 → PCM"| REN["WASAPI Shared Render<br/>AudioCategory_Other"]
    REN --> HP["Default Output (Headphones)"]
    VOL["IAudioEndpointVolumeCallback"] -.->|"Zero-polling health"| UI["Native Win32 Industrial UI"]
    METER -.->|"33 ms active timer"| UI
```

## Download & Usage

Download the latest executable from [Releases](https://github.com/Fae42/sidetone-lite/releases/latest) and run it directly — no installation required.

**Use headphones, preferably wired ones.** Speakers can cause feedback, while Bluetooth audio adds latency of its own.

- Select a microphone and click Start. Stop monitoring before switching input devices.
- 100% represents unity gain. Higher values also amplify the noise floor, and excessive gain may sound compressed.
- Hover over the Noise Gate keycap and scroll the mouse wheel (or press `Left`/`Right` when focused) to tune the gate threshold between `-60 dB` and `-24 dB`.
- Real end-to-end latency depends on the Windows audio engine, drivers, and headphones, not just the period shown in the status bar.
- `Jianting.ini` is stored next to the executable and records the device ID, volume, noise-gate toggle, and threshold (`GateThresholdDb`). If the directory is read-only, monitoring still works without persistence.
- No recording, continuous AI denoising, virtual audio device, exclusive mode, or multi-output routing.

## Small, fast, and measurably lightweight

| Measured metric | Result | Notes |
| --- | ---: | --- |
| Executable size | **86.5 KiB** (88,576 B) | Single file, zero packers, exact 8 Windows system DLLs |
| Working set / private memory | About 18.9 MiB / 5.4 MiB | Pure native C++20 + Win32, no heavyweight runtime |
| Thread count | 6 | Zero animation/meter timer wakeups when idle |
| Average CPU over 20 minutes | About 0.35% of one core | Measured during extended monitoring (v1.0.0) |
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

Test coverage includes (13 automated tests):

- `AppSettings` round trip, missing-key defaults, negative `GateThresholdDb` (`-60..-24`) & volume clamping, and empty-ID protection
- High-ratio resampling (192 kHz → 48 kHz) across packet boundaries
- Ring-buffer overflow dropping and silence padding
- Soft-clip boundaries and normal-signal transparency
- Noise-gate open/close/bypass transitions, RAW DC offset & 30 Hz rumble rejection, isolated single-sample spike immunity, dual-threshold hysteresis + 140 ms hold, and dynamic `SetThresholdDb` tuning
- End-to-end `AudioPipeline` checks: recovery after extreme loud shout, post-gate/pre-gain meter peak under 400% boost, discontinuity reset & underrun re-priming, mono/stereo mixing, and silent-packet handling
- UI metrics: non-linear volume slider round trip & unity `100%` snapping, logarithmic dB meter curve bounds, and `EaseOutCubic` easing

CI runs the same build and tests on every push and pull request, reports the binary size, and uploads the Windows x64 executable.

## Privacy

Audio is processed strictly in local memory. There is no network access, no recording to disk, and no startup registration. Only your last microphone ID, volume, noise-gate state, and threshold are saved locally.

## Project Layout

```text
src/
  com_utils.h          RAII COM, Win32 handle, and CoTaskMem wrappers
  dsp.h / dsp.cpp      PCM conversion, ring buffer, resampler, soft clip, RAW noise gate
  audio_pipeline.*     Testable real-time audio processing pipeline & post-gate metering
  audio_engine.*       Win32 thread, WASAPI raw shared streams, enumeration, mic health watcher
  settings.*           INI persistence (device ID, volume, noise gate & threshold)
  app_window.*         Double-buffered GDI+ industrial UI, 14-seg LED meter, 60 fps switch & popup
  ui_metrics.h         Non-linear fader, dB meter, and EaseOutCubic easing math
  ui_theme.*           Industrial graphite palette and GDI+ vector/icon primitives
  noexcept_runtime.cpp Minimal -fno-exceptions new/delete & abort stubs (zero libstdc++ bloat)
  main.cpp             Entry point and DPI awareness
tests/                 Zero-dependency automated unit tests (13 checks)
docs/                  Design notes, banner, screenshots, and release notes
build.ps1 / test.ps1   Build and test scripts
.github/               CI workflow and Issue/PR templates
```

## Contributing

Issues and pull requests are welcome. Please read [CONTRIBUTING.md](CONTRIBUTING.md) before making changes and ensure both `./build.ps1` and `./test.ps1` pass.

## License

[MITNC-1.1](LICENSE) (MIT + No Capture License — source-available, not an OSI-approved open-source license).
