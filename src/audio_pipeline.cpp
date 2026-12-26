#include "audio_pipeline.h"

#include <algorithm>
#include <cmath>

void AudioPipeline::Configure(
    const PcmFormat& captureFormat,
    const PcmFormat& renderFormat,
    size_t targetFrames,
    float initialGain) {
    captureFormat_ = captureFormat;
    renderFormat_ = renderFormat;
    targetFrames_ = std::max<size_t>(1, targetFrames);

    const size_t ringCapacity = std::max<size_t>(
        static_cast<size_t>(renderFormat_.sampleRate) / 4,
        targetFrames_ * 4);
    ring_.Reset(ringCapacity, renderFormat_.channels);
    converter_.Reset(
        captureFormat_.sampleRate, captureFormat_.channels,
        renderFormat_.sampleRate, renderFormat_.channels);
    gate_.Reset(renderFormat_.sampleRate, renderFormat_.channels);
    gate_.SetThresholdDb(lastGateThresholdDb_);

    const size_t initialCaptureSamples = std::max<size_t>(
        static_cast<size_t>(captureFormat_.sampleRate) / 20,
        static_cast<size_t>(1024)) * captureFormat_.channels;
    const size_t initialRenderSamples = ringCapacity * renderFormat_.channels;
    captureScratch_.assign(initialCaptureSamples, 0.0f);
    renderScratch_.assign(initialRenderSamples, 0.0f);

    primed_ = false;
    currentGain_ = std::clamp(initialGain, 0.0f, 8.0f);
}

void AudioPipeline::OnCaptureDiscontinuity() {
    converter_.Reset(
        captureFormat_.sampleRate, captureFormat_.channels,
        renderFormat_.sampleRate, renderFormat_.channels);
}

void AudioPipeline::SetNoiseGateThresholdDb(float openDb) noexcept {
    const float clamped = std::clamp(openDb, -60.0f, -24.0f);
    if (clamped != lastGateThresholdDb_) {
        lastGateThresholdDb_ = clamped;
        gate_.SetThresholdDb(clamped);
    }
}

float AudioPipeline::PushCapture(const BYTE* data, size_t frames, bool silent) {
    if (frames == 0 || captureFormat_.channels == 0) {
        return 0.0f;
    }
    const size_t sampleCount = frames * captureFormat_.channels;
    if (captureScratch_.size() < sampleCount) {
        captureScratch_.resize(sampleCount);
    }

    float packetPeak = 0.0f;
    if (silent || data == nullptr) {
        std::fill_n(captureScratch_.data(), sampleCount, 0.0f);
    } else {
        ConvertToFloat(data, frames, captureFormat_, captureScratch_.data());
        for (size_t i = 0; i < sampleCount; ++i) {
            packetPeak = std::max(packetPeak, std::abs(captureScratch_[i]));
        }
    }

    const double level = static_cast<double>(ring_.Size()) / static_cast<double>(targetFrames_);
    const double speed = std::clamp(1.0 + (level - 1.0) * 0.005, 0.98, 1.02);
    converter_.Process(captureScratch_.data(), frames, speed, ring_);
    return packetPeak;
}

size_t AudioPipeline::PullRender(
    BYTE* output,
    size_t frames,
    float targetGain,
    bool noiseGateEnabled,
    float* outPostGatePeak) {
    if (frames == 0 || renderFormat_.channels == 0 || output == nullptr) {
        if (outPostGatePeak) {
            *outPostGatePeak = 0.0f;
        }
        return 0;
    }
    const size_t sampleCount = frames * renderFormat_.channels;
    if (renderScratch_.size() < sampleCount) {
        renderScratch_.resize(sampleCount);
    }

    size_t read = 0;
    if (primed_ || ring_.Size() >= targetFrames_) {
        primed_ = true;
        read = ring_.Read(renderScratch_.data(), frames);
        if (read == 0) {
            primed_ = false;
        }
    } else {
        std::fill_n(renderScratch_.data(), sampleCount, 0.0f);
    }

    gate_.Process(renderScratch_.data(), frames, noiseGateEnabled);

    if (outPostGatePeak) {
        float postGatePeak = 0.0f;
        if (read > 0) {
            for (size_t i = 0; i < sampleCount; ++i) {
                postGatePeak = std::max(postGatePeak, std::abs(renderScratch_[i]));
            }
        }
        *outPostGatePeak = postGatePeak;
    }

    const float clampedTarget = std::clamp(targetGain, 0.0f, 8.0f);
    const float gainStep = 1.0f / std::max(1.0f, static_cast<float>(renderFormat_.sampleRate) * 0.005f);
    for (size_t frame = 0; frame < frames; ++frame) {
        if (currentGain_ < clampedTarget) {
            currentGain_ = std::min(clampedTarget, currentGain_ + gainStep);
        } else if (currentGain_ > clampedTarget) {
            currentGain_ = std::max(clampedTarget, currentGain_ - gainStep);
        }
        const size_t base = frame * renderFormat_.channels;
        for (uint16_t channel = 0; channel < renderFormat_.channels; ++channel) {
            renderScratch_[base + channel] *= currentGain_;
        }
    }

    ConvertFromFloat(renderScratch_.data(), frames, renderFormat_, output);
    return read;
}

size_t AudioPipeline::BufferedFrames() const noexcept {
    return ring_.Size();
}

bool AudioPipeline::IsPrimed() const noexcept {
    return primed_;
}

float AudioPipeline::CurrentGain() const noexcept {
    return currentGain_;
}
