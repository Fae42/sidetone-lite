#include "dsp.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace {
template <typename T>
T ReadUnaligned(const BYTE* input) {
    T value;
    std::memcpy(&value, input, sizeof(value));
    return value;
}
}

bool DescribePcmFormat(const WAVEFORMATEX& format, PcmFormat& result) {
    WORD tag = format.wFormatTag;
    WORD bits = format.wBitsPerSample;
    if (tag == WAVE_FORMAT_EXTENSIBLE) {
        if (format.cbSize < sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX)) {
            return false;
        }
        const auto& extended = reinterpret_cast<const WAVEFORMATEXTENSIBLE&>(format);
        if (extended.SubFormat == KSDATAFORMAT_SUBTYPE_PCM) {
            tag = WAVE_FORMAT_PCM;
        } else if (extended.SubFormat == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT) {
            tag = WAVE_FORMAT_IEEE_FLOAT;
        } else {
            return false;
        }
    }

    result.sampleRate = format.nSamplesPerSec;
    result.channels = format.nChannels;
    if (result.sampleRate == 0 || result.channels == 0) {
        return false;
    }
    if (tag == WAVE_FORMAT_IEEE_FLOAT && bits == 32) {
        result.kind = SampleKind::Float32;
        return true;
    }
    if (tag == WAVE_FORMAT_PCM) {
        if (bits == 16) {
            result.kind = SampleKind::Int16;
            return true;
        }
        if (bits == 24) {
            result.kind = SampleKind::Int24;
            return true;
        }
        if (bits == 32) {
            result.kind = SampleKind::Int32;
            return true;
        }
    }
    return false;
}

void ConvertToFloat(const BYTE* input, size_t frames, const PcmFormat& format, float* output) {
    const size_t samples = frames * format.channels;
    for (size_t i = 0; i < samples; ++i) {
        switch (format.kind) {
        case SampleKind::Float32:
            output[i] = ReadUnaligned<float>(input + i * 4);
            break;
        case SampleKind::Int16:
            output[i] = static_cast<float>(ReadUnaligned<int16_t>(input + i * 2)) / 32768.0f;
            break;
        case SampleKind::Int24: {
            const BYTE* sample = input + i * 3;
            int32_t value = (static_cast<int32_t>(sample[0]) << 8) |
                (static_cast<int32_t>(sample[1]) << 16) |
                (static_cast<int32_t>(sample[2]) << 24);
            output[i] = static_cast<float>(value) / 2147483648.0f;
            break;
        }
        case SampleKind::Int32:
            output[i] = static_cast<float>(ReadUnaligned<int32_t>(input + i * 4)) / 2147483648.0f;
            break;
        }
    }
}

namespace {
float SoftClipSample(float sample) {
    const float magnitude = std::abs(sample);
    if (magnitude <= 0.8f) {
        return sample;
    }
    const float sign = sample < 0 ? -1.0f : 1.0f;
    if (magnitude >= 1.2f) {
        return sign;
    }
    const float delta = magnitude - 0.8f;
    return sign * (0.8f + delta - delta * delta / 0.8f);
}
}

void ConvertFromFloat(const float* input, size_t frames, const PcmFormat& format, BYTE* output) {
    const size_t samples = frames * format.channels;
    for (size_t i = 0; i < samples; ++i) {
        const float value = SoftClipSample(input[i]);
        switch (format.kind) {
        case SampleKind::Float32: {
            const float converted = value;
            std::memcpy(output + i * 4, &converted, sizeof(converted));
            break;
        }
        case SampleKind::Int16: {
            const int16_t converted = static_cast<int16_t>(std::lround(value * 32767.0f));
            std::memcpy(output + i * 2, &converted, sizeof(converted));
            break;
        }
        case SampleKind::Int24: {
            const int32_t converted = static_cast<int32_t>(std::lround(value * 8388607.0f));
            output[i * 3] = static_cast<BYTE>(converted & 0xff);
            output[i * 3 + 1] = static_cast<BYTE>((converted >> 8) & 0xff);
            output[i * 3 + 2] = static_cast<BYTE>((converted >> 16) & 0xff);
            break;
        }
        case SampleKind::Int32: {
            const int32_t converted = static_cast<int32_t>(std::llround(static_cast<double>(value) * 2147483647.0));
            std::memcpy(output + i * 4, &converted, sizeof(converted));
            break;
        }
        }
    }
}

AudioRingBuffer::AudioRingBuffer(size_t capacityFrames, uint16_t channels) {
    Reset(capacityFrames, channels);
}

void AudioRingBuffer::Reset(size_t capacityFrames, uint16_t channels) {
    data_.assign(capacityFrames * channels, 0);
    capacityFrames_ = capacityFrames;
    channels_ = channels;
    readFrame_ = 0;
    writeFrame_ = 0;
    countFrames_ = 0;
}

void AudioRingBuffer::Drop(size_t frames) {
    const size_t dropped = std::min(frames, countFrames_);
    readFrame_ = (readFrame_ + dropped) % capacityFrames_;
    countFrames_ -= dropped;
}

void AudioRingBuffer::Write(const float* input, size_t frames) {
    if (frames == 0 || capacityFrames_ == 0) {
        return;
    }
    if (frames >= capacityFrames_) {
        input += (frames - capacityFrames_) * channels_;
        frames = capacityFrames_;
        readFrame_ = 0;
        writeFrame_ = 0;
        countFrames_ = 0;
    }
    if (frames > capacityFrames_ - countFrames_) {
        Drop(frames - (capacityFrames_ - countFrames_));
    }

    const size_t first = std::min(frames, capacityFrames_ - writeFrame_);
    std::memcpy(data_.data() + writeFrame_ * channels_, input, first * channels_ * sizeof(float));
    const size_t second = frames - first;
    if (second > 0) {
        std::memcpy(data_.data(), input + first * channels_, second * channels_ * sizeof(float));
    }
    writeFrame_ = (writeFrame_ + frames) % capacityFrames_;
    countFrames_ += frames;
}

size_t AudioRingBuffer::Read(float* output, size_t frames) {
    const size_t available = std::min(frames, countFrames_);
    const size_t first = std::min(available, capacityFrames_ - readFrame_);
    std::memcpy(output, data_.data() + readFrame_ * channels_, first * channels_ * sizeof(float));
    const size_t second = available - first;
    if (second > 0) {
        std::memcpy(output + first * channels_, data_.data(), second * channels_ * sizeof(float));
    }
    readFrame_ = (readFrame_ + available) % capacityFrames_;
    countFrames_ -= available;
    if (available < frames) {
        std::memset(output + available * channels_, 0, (frames - available) * channels_ * sizeof(float));
    }
    return available;
}

size_t AudioRingBuffer::Size() const {
    return countFrames_;
}

void StreamConverter::Reset(uint32_t inputRate, uint16_t inputChannels, uint32_t outputRate, uint16_t outputChannels) {
    inputRate_ = inputRate;
    inputChannels_ = inputChannels;
    outputRate_ = outputRate;
    outputChannels_ = outputChannels;
    pending_.clear();
    converted_.clear();
    position_ = 0;
}

void StreamConverter::Process(const float* input, size_t inputFrames, double speed, AudioRingBuffer& output) {
    const size_t oldFrames = pending_.size() / outputChannels_;
    pending_.resize((oldFrames + inputFrames) * outputChannels_);
    for (size_t frame = 0; frame < inputFrames; ++frame) {
        const float* source = input + frame * inputChannels_;
        float* destination = pending_.data() + (oldFrames + frame) * outputChannels_;
        if (inputChannels_ == outputChannels_) {
            std::memcpy(destination, source, outputChannels_ * sizeof(float));
        } else if (inputChannels_ == 1) {
            std::fill(destination, destination + outputChannels_, source[0]);
        } else if (outputChannels_ == 1) {
            float sum = 0;
            for (uint16_t channel = 0; channel < inputChannels_; ++channel) {
                sum += source[channel];
            }
            destination[0] = sum / inputChannels_;
        } else {
            const uint16_t copied = std::min(inputChannels_, outputChannels_);
            std::memcpy(destination, source, copied * sizeof(float));
            std::fill(destination + copied, destination + outputChannels_, 0);
        }
    }

    converted_.clear();
    const size_t totalFrames = pending_.size() / outputChannels_;
    const double step = static_cast<double>(inputRate_) / outputRate_ * speed;
    while (position_ + 1 < totalFrames) {
        const size_t left = static_cast<size_t>(position_);
        const float fraction = static_cast<float>(position_ - left);
        for (uint16_t channel = 0; channel < outputChannels_; ++channel) {
            const float a = pending_[left * outputChannels_ + channel];
            const float b = pending_[(left + 1) * outputChannels_ + channel];
            converted_.push_back(a + (b - a) * fraction);
        }
        position_ += step;
    }

    const size_t consumed = std::min(static_cast<size_t>(position_), totalFrames);
    position_ -= consumed;
    const size_t remainingSamples = pending_.size() - consumed * outputChannels_;
    if (consumed > 0) {
        std::memmove(pending_.data(), pending_.data() + consumed * outputChannels_, remainingSamples * sizeof(float));
    }
    pending_.resize(remainingSamples);
    output.Write(converted_.data(), converted_.size() / outputChannels_);
}

void NoiseGate::Reset(uint32_t sampleRate, uint16_t channels) {
    constexpr double kTwoPi = 6.28318530717958647692;
    const double fs = static_cast<double>(std::max<uint32_t>(1, sampleRate));

    channels_ = channels;
    invChannels_ = channels > 0 ? (1.0f / static_cast<float>(channels)) : 0.0f;

    // Sidechain 1-pole 100 Hz HPF: strips DC offset, 50/60 Hz hum, and fan rumble.
    scHpAlpha_ = static_cast<float>(std::exp(-kTwoPi * 100.0 / fs));
    scPrevX_ = 0.0f;
    scPrevY_ = 0.0f;

    // RMS envelope follower: 3 ms attack, 25 ms release on squared sidechain.
    envAttackCoeff_ = static_cast<float>(1.0 - std::exp(-1.0 / std::max(1.0, fs * 0.003)));
    envReleaseCoeff_ = static_cast<float>(1.0 - std::exp(-1.0 / std::max(1.0, fs * 0.025)));
    envSq_ = 0.0f;

    // Schmitt trigger hysteresis: default -50 dBFS open / -56 dBFS close, 140 ms hold.
    SetThresholdDb(-50.0f);
    holdFrames_ = static_cast<size_t>(std::max<uint32_t>(1, sampleRate)) * 140 / 1000;
    holdRemaining_ = 0;
    gateOpen_ = false;

    // Smooth VCA-style gain ramp: 4 ms attack (99% in 4 ms), 180 ms release (-60 dB in 180 ms).
    gainAttackCoeff_ = static_cast<float>(1.0 - std::exp(-4.60517019 / std::max(1.0, fs * 0.004)));
    gainReleaseCoeff_ = static_cast<float>(1.0 - std::exp(-6.90775528 / std::max(1.0, fs * 0.180)));
    gain_ = 1.0f;

    // Output 20 Hz 1-pole DC blocker (prevents open/close DC thump on RAW mics).
    dcR_ = static_cast<float>(std::exp(-kTwoPi * 20.0 / fs));
    std::memset(dcPrevX_, 0, sizeof(dcPrevX_));
    std::memset(dcPrevY_, 0, sizeof(dcPrevY_));
    wasEnabled_ = false;
}

void NoiseGate::SetThresholdDb(float openDb) noexcept {
    // 10^(dB / 20) == exp(dB * ln(10) / 20); reuses exp() without pulling in pow().
    constexpr double kDbToLn = 0.1151292546497022842;
    const double clamped = static_cast<double>(std::clamp(openDb, -60.0f, -24.0f));
    openThreshold_ = static_cast<float>(std::exp(clamped * kDbToLn));
    closeThreshold_ = static_cast<float>(std::exp((clamped - 6.0) * kDbToLn));
}

void NoiseGate::Process(float* samples, size_t frames, bool enabled) {
    if (samples == nullptr || frames == 0 || channels_ == 0) {
        return;
    }

    if (!enabled) {
        if (wasEnabled_) {
            scPrevX_ = 0.0f;
            scPrevY_ = 0.0f;
            envSq_ = 0.0f;
            holdRemaining_ = 0;
            gateOpen_ = false;
            std::memset(dcPrevX_, 0, sizeof(dcPrevX_));
            std::memset(dcPrevY_, 0, sizeof(dcPrevY_));
            wasEnabled_ = false;
        }
        if (gain_ == 1.0f) {
            return;
        }
        for (size_t frame = 0; frame < frames; ++frame) {
            gain_ += gainAttackCoeff_ * (1.0f - gain_);
            if (gain_ > 1.0f - 1e-4f) {
                gain_ = 1.0f;
            }
            const size_t base = frame * channels_;
            for (uint16_t ch = 0; ch < channels_; ++ch) {
                samples[base + ch] *= gain_;
            }
            if (gain_ == 1.0f) {
                return;
            }
        }
        return;
    }

    wasEnabled_ = true;
    const uint16_t dcChannels = static_cast<uint16_t>(std::min<size_t>(channels_, kMaxDcChannels));

    for (size_t frame = 0; frame < frames; ++frame) {
        const size_t base = frame * channels_;

        // 1. Mono average sidechain sum.
        float mono = 0.0f;
        for (uint16_t ch = 0; ch < channels_; ++ch) {
            mono += samples[base + ch];
        }
        mono *= invChannels_;

        // 2. 100 Hz 1-pole sidechain HPF.
        float hp = scHpAlpha_ * (scPrevY_ + mono - scPrevX_);
        scPrevX_ = mono;
        if (std::abs(hp) < 1e-15f) {
            hp = 0.0f;
        }
        scPrevY_ = hp;

        // 3. Fast-attack / smooth-release RMS envelope follower.
        const float hpSq = hp * hp;
        const float envCoeff = (hpSq > envSq_) ? envAttackCoeff_ : envReleaseCoeff_;
        envSq_ += envCoeff * (hpSq - envSq_);
        if (envSq_ < 1e-12f) {
            envSq_ = 0.0f;
        }
        const float rms = std::sqrt(envSq_);

        // 4. Dual-threshold Schmitt trigger hysteresis + 140 ms hold timer.
        if (!gateOpen_) {
            if (rms >= openThreshold_) {
                gateOpen_ = true;
                holdRemaining_ = holdFrames_;
            }
        } else {
            if (rms >= closeThreshold_) {
                holdRemaining_ = holdFrames_;
            } else if (holdRemaining_ > 0) {
                --holdRemaining_;
            } else {
                gateOpen_ = false;
            }
        }

        // 5. Smooth gain ramp with exact 0.0f and 1.0f endpoints.
        const float target = gateOpen_ ? 1.0f : 0.0f;
        const float gainCoeff = (target > gain_) ? gainAttackCoeff_ : gainReleaseCoeff_;
        gain_ += gainCoeff * (target - gain_);
        if (target == 0.0f && gain_ < 1e-4f) {
            gain_ = 0.0f;
        } else if (target == 1.0f && gain_ > 1.0f - 1e-4f) {
            gain_ = 1.0f;
        }

        // 6. Per-channel 20 Hz DC blocker + gate attenuation.
        for (uint16_t ch = 0; ch < dcChannels; ++ch) {
            const float x = samples[base + ch];
            float y = x - dcPrevX_[ch] + dcR_ * dcPrevY_[ch];
            dcPrevX_[ch] = x;
            if (std::abs(y) < 1e-15f) {
                y = 0.0f;
            }
            dcPrevY_[ch] = y;
            samples[base + ch] = y * gain_;
        }
        for (uint16_t ch = dcChannels; ch < channels_; ++ch) {
            samples[base + ch] *= gain_;
        }
    }
}
