#pragma once

#include <windows.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <ksmedia.h>
#include <cstddef>
#include <cstdint>
#include <vector>

enum class SampleKind {
    Float32,
    Int16,
    Int24,
    Int32,
};

struct PcmFormat {
    SampleKind kind;
    uint32_t sampleRate;
    uint16_t channels;
};

bool DescribePcmFormat(const WAVEFORMATEX& format, PcmFormat& result);
void ConvertToFloat(const BYTE* input, size_t frames, const PcmFormat& format, float* output);
void ConvertFromFloat(const float* input, size_t frames, const PcmFormat& format, BYTE* output);

class AudioRingBuffer {
public:
    AudioRingBuffer() = default;
    AudioRingBuffer(size_t capacityFrames, uint16_t channels);

    void Reset(size_t capacityFrames, uint16_t channels);
    void Write(const float* input, size_t frames);
    size_t Read(float* output, size_t frames);
    size_t Size() const;

private:
    void Drop(size_t frames);

    std::vector<float> data_;
    size_t capacityFrames_ = 0;
    size_t readFrame_ = 0;
    size_t writeFrame_ = 0;
    size_t countFrames_ = 0;
    uint16_t channels_ = 0;
};

class StreamConverter {
public:
    void Reset(uint32_t inputRate, uint16_t inputChannels, uint32_t outputRate, uint16_t outputChannels);
    void Process(const float* input, size_t inputFrames, double speed, AudioRingBuffer& output);

private:
    std::vector<float> pending_;
    std::vector<float> converted_;
    double position_ = 0;
    uint32_t inputRate_ = 0;
    uint32_t outputRate_ = 0;
    uint16_t inputChannels_ = 0;
    uint16_t outputChannels_ = 0;
};

class NoiseGate {
public:
    void Reset(uint32_t sampleRate, uint16_t channels);
    void SetThresholdDb(float openDb) noexcept;
    void Process(float* samples, size_t frames, bool enabled);

private:
    static constexpr size_t kMaxDcChannels = 8;

    uint16_t channels_ = 0;
    float invChannels_ = 0.0f;

    // Sidechain 100 Hz 1-pole high-pass filter (strips RAW DC & 50/60 Hz hum).
    float scHpAlpha_ = 0.0f;
    float scPrevX_ = 0.0f;
    float scPrevY_ = 0.0f;

    // Fast-attack / smooth-release RMS envelope follower on squared sidechain.
    float envAttackCoeff_ = 0.0f;
    float envReleaseCoeff_ = 0.0f;
    float envSq_ = 0.0f;

    // Dual-threshold Schmitt trigger hysteresis + hold timer.
    float openThreshold_ = 0.0f;
    float closeThreshold_ = 0.0f;
    size_t holdFrames_ = 0;
    size_t holdRemaining_ = 0;
    bool gateOpen_ = false;

    // Smooth gain ramp.
    float gainAttackCoeff_ = 0.0f;
    float gainReleaseCoeff_ = 0.0f;
    float gain_ = 1.0f;

    // Per-channel 20 Hz 1-pole DC blocker (active only when enabled).
    float dcR_ = 0.0f;
    float dcPrevX_[kMaxDcChannels]{};
    float dcPrevY_[kMaxDcChannels]{};
    bool wasEnabled_ = false;
};
