#pragma once

#include "dsp.h"

#include <cstddef>
#include <vector>

class AudioPipeline {
public:
    void Configure(
        const PcmFormat& captureFormat,
        const PcmFormat& renderFormat,
        size_t targetFrames,
        float initialGain = 0.5f);

    void OnCaptureDiscontinuity();
    void SetNoiseGateThresholdDb(float openDb) noexcept;

    // Converts a captured packet to float, computes peak magnitude for metering,
    // applies drift-compensating resampling, and writes to the internal ring buffer.
    float PushCapture(const BYTE* data, size_t frames, bool silent);

    // Pulls render frames with priming/underrun silence, optional noise gate,
    // 5 ms smoothed gain ramping, and soft clipping. Returns frames read from the
    // ring buffer (0 means the caller should flag AUDCLNT_BUFFERFLAGS_SILENT).
    // If outPostGatePeak is non-null, writes the post-gate (pre-gain) peak
    // magnitude for level metering.
    size_t PullRender(
        BYTE* output,
        size_t frames,
        float targetGain,
        bool noiseGateEnabled,
        float* outPostGatePeak = nullptr);

    size_t BufferedFrames() const noexcept;
    bool IsPrimed() const noexcept;
    float CurrentGain() const noexcept;

private:
    PcmFormat captureFormat_{};
    PcmFormat renderFormat_{};
    size_t targetFrames_ = 0;
    AudioRingBuffer ring_;
    StreamConverter converter_;
    NoiseGate gate_;
    std::vector<float> captureScratch_;
    std::vector<float> renderScratch_;
    bool primed_ = false;
    float currentGain_ = 0.5f;
    float lastGateThresholdDb_ = -50.0f;
};
