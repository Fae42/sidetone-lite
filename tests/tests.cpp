#include "audio_pipeline.h"
#include "dsp.h"
#include "settings.h"
#include "ui_metrics.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#include <windows.h>

namespace {
struct ConfigCleanup {
    ~ConfigCleanup() {
        const std::wstring path = settings::GetSettingsPath();
        if (!path.empty()) {
            DeleteFileW(path.c_str());
        }
    }
};

#define CHECK(condition) \
    do { \
        if (!(condition)) { \
            std::fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #condition); \
            return false; \
        } \
    } while (false)

bool TestSettingsRoundTripAndClamping() {
    ConfigCleanup cleanup;

    // Missing file returns defaults.
    const settings::AppSettings defaults = settings::LoadSettings();
    CHECK(defaults.inputId.empty());
    CHECK(defaults.volumePercent == 50);
    CHECK(!defaults.noiseGate);

    // Full save & load round trip.
    settings::SaveSettings({L"device-test-id", 135, true});
    const settings::AppSettings loaded = settings::LoadSettings();
    CHECK(loaded.inputId == L"device-test-id");
    CHECK(loaded.volumePercent == 135);
    CHECK(loaded.noiseGate);

    // Empty inputId does not erase previously saved LastInputId; volume clamps to [0, 800].
    settings::SaveSettings({L"", 999, false});
    const settings::AppSettings clampedHigh = settings::LoadSettings();
    CHECK(clampedHigh.inputId == L"device-test-id");
    CHECK(clampedHigh.volumePercent == 800);
    CHECK(!clampedHigh.noiseGate);

    settings::SaveSettings({L"", -42, true});
    const settings::AppSettings clampedLow = settings::LoadSettings();
    CHECK(clampedLow.inputId == L"device-test-id");
    CHECK(clampedLow.volumePercent == 0);
    CHECK(clampedLow.noiseGate);

    return true;
}

bool TestHighRateResamplingAcrossPackets() {
    AudioRingBuffer ring(4096, 1);
    StreamConverter converter;
    converter.Reset(192000, 1, 48000, 1);
    const std::vector<float> packet(480, 0.5f);
    converter.Process(packet.data(), packet.size(), 0.995, ring);
    const size_t first = ring.Size();
    CHECK(first >= 100 && first <= 130);
    converter.Process(packet.data(), packet.size(), 0.995, ring);
    const size_t total = ring.Size();
    CHECK(total >= 200 && total <= 260);
    std::vector<float> output(total);
    CHECK(ring.Read(output.data(), output.size()) == total);
    for (float sample : output) {
        CHECK(std::abs(sample - 0.5f) < 0.00001f);
    }
    return true;
}

bool TestRingBufferDropsOldestAndPadsSilence() {
    AudioRingBuffer ring(4, 1);
    const float input[] = {0, 1, 2, 3, 4, 5};
    ring.Write(input, 6);
    CHECK(ring.Size() == 4);
    float output[6]{};
    CHECK(ring.Read(output, 6) == 4);
    CHECK(output[0] == 2 && output[1] == 3 && output[2] == 4 && output[3] == 5);
    CHECK(output[4] == 0 && output[5] == 0);
    return true;
}

bool TestSoftClipPreservesNormalAndBoundsPeaks() {
    const PcmFormat format{SampleKind::Float32, 48000, 1};
    const float input[] = {-2, -1.2f, -1, -0.8f, -0.5f, 0, 0.5f, 0.8f, 1, 1.2f, 2};
    BYTE output[sizeof(input)]{};
    ConvertFromFloat(input, 11, format, output);
    const auto* samples = reinterpret_cast<const float*>(output);
    CHECK(samples[0] == -1 && samples[1] == -1);
    CHECK(std::abs(samples[2] + 0.95f) < 0.00001f);
    CHECK(samples[3] == -0.8f && samples[4] == -0.5f && samples[5] == 0);
    CHECK(samples[6] == 0.5f && samples[7] == 0.8f);
    CHECK(std::abs(samples[8] - 0.95f) < 0.00001f);
    CHECK(samples[9] == 1 && samples[10] == 1);
    return true;
}

bool TestNoiseGateClosesOpensAndBypassesSmoothly() {
    NoiseGate gate;
    gate.Reset(48000, 1);
    std::vector<float> quiet(24000, 0.001f);
    gate.Process(quiet.data(), quiet.size(), true);
    CHECK(quiet.back() == 0);
    std::vector<float> voice(4800, 0.2f);
    gate.Process(voice.data(), voice.size(), true);
    CHECK(voice.back() > 0.15f);
    std::vector<float> bypass(4800, 0.2f);
    gate.Process(bypass.data(), bypass.size(), false);
    CHECK(bypass.back() > 0.199f);
    return true;
}

bool TestPipelineNoStickyAttenuationAfterLoudShout() {
    const PcmFormat format{SampleKind::Float32, 48000, 1};
    AudioPipeline pipeline;
    pipeline.Configure(format, format, 240, 1.0f);

    // Push normal speech (0.25) and verify priming + unity output.
    const std::vector<float> normal(480, 0.25f);
    std::vector<float> rendered(480, 0.0f);
    const float peakNormal = pipeline.PushCapture(
        reinterpret_cast<const BYTE*>(normal.data()), normal.size(), false);
    CHECK(std::abs(peakNormal - 0.25f) < 0.0001f);
    CHECK(pipeline.IsPrimed() == false);
    const size_t readNormal = pipeline.PullRender(
        reinterpret_cast<BYTE*>(rendered.data()), 240, 1.0f, false);
    CHECK(readNormal == 240);
    CHECK(pipeline.IsPrimed());
    CHECK(std::abs(rendered[120] - 0.25f) < 0.001f);

    // Push an extreme loud shout (4.0f) — soft clipper must bound output without latching gain down.
    const std::vector<float> shout(480, 4.0f);
    const float peakShout = pipeline.PushCapture(
        reinterpret_cast<const BYTE*>(shout.data()), shout.size(), false);
    CHECK(std::abs(peakShout - 4.0f) < 0.0001f);
    for (int i = 0; i < 4; ++i) {
        pipeline.PullRender(reinterpret_cast<BYTE*>(rendered.data()), 240, 1.0f, true);
        pipeline.PushCapture(reinterpret_cast<const BYTE*>(shout.data()), 240, false);
    }
    CHECK(std::abs(rendered[120] - 1.0f) < 0.001f);

    // Immediately return to normal speech (0.25f) — output must recover to full 0.25f.
    for (int i = 0; i < 6; ++i) {
        pipeline.PushCapture(reinterpret_cast<const BYTE*>(normal.data()), 240, false);
        pipeline.PullRender(reinterpret_cast<BYTE*>(rendered.data()), 240, 1.0f, true);
    }
    CHECK(std::abs(rendered[120] - 0.25f) < 0.001f);
    CHECK(std::abs(pipeline.CurrentGain() - 1.0f) < 0.0001f);
    return true;
}

bool TestPipelineDiscontinuityAndUnderrunReprime() {
    const PcmFormat format{SampleKind::Float32, 48000, 1};
    AudioPipeline pipeline;
    pipeline.Configure(format, format, 240, 1.0f);

    const std::vector<float> tone(480, 0.3f);
    pipeline.PushCapture(reinterpret_cast<const BYTE*>(tone.data()), tone.size(), false);
    std::vector<float> out(480, 1.0f);
    CHECK(pipeline.PullRender(reinterpret_cast<BYTE*>(out.data()), 240, 1.0f, false) == 240);
    CHECK(pipeline.IsPrimed());

    // Simulate discontinuity and drain buffer completely to force underrun + re-prime.
    pipeline.OnCaptureDiscontinuity();
    pipeline.PullRender(reinterpret_cast<BYTE*>(out.data()), 480, 1.0f, false);
    const size_t emptyRead = pipeline.PullRender(reinterpret_cast<BYTE*>(out.data()), 240, 1.0f, false);
    CHECK(emptyRead == 0);
    CHECK(!pipeline.IsPrimed());
    CHECK(out[0] == 0.0f && out[239] == 0.0f);

    // Pushing new audio should re-prime cleanly.
    pipeline.PushCapture(reinterpret_cast<const BYTE*>(tone.data()), tone.size(), false);
    CHECK(pipeline.PullRender(reinterpret_cast<BYTE*>(out.data()), 240, 1.0f, false) == 240);
    CHECK(pipeline.IsPrimed());
    CHECK(std::abs(out[120] - 0.3f) < 0.001f);
    return true;
}

bool TestPipelineChannelMixingAndSilentFlag() {
    // Mono capture -> stereo render.
    {
        const PcmFormat mono{SampleKind::Float32, 48000, 1};
        const PcmFormat stereo{SampleKind::Float32, 48000, 2};
        AudioPipeline pipeline;
        pipeline.Configure(mono, stereo, 128, 1.0f);

        const std::vector<float> in(256, 0.4f);
        CHECK(std::abs(pipeline.PushCapture(reinterpret_cast<const BYTE*>(in.data()), 256, false) - 0.4f) < 0.0001f);
        std::vector<float> out(256 * 2, 0.0f);
        CHECK(pipeline.PullRender(reinterpret_cast<BYTE*>(out.data()), 128, 1.0f, false) == 128);
        CHECK(std::abs(out[128] - 0.4f) < 0.001f);
        CHECK(std::abs(out[129] - 0.4f) < 0.001f);

        // Silent packet reports 0 peak.
        CHECK(pipeline.PushCapture(reinterpret_cast<const BYTE*>(in.data()), 128, true) == 0.0f);
    }

    // Stereo capture -> mono render.
    {
        const PcmFormat stereo{SampleKind::Float32, 48000, 2};
        const PcmFormat mono{SampleKind::Float32, 48000, 1};
        AudioPipeline pipeline;
        pipeline.Configure(stereo, mono, 128, 1.0f);

        std::vector<float> in(256 * 2);
        for (size_t i = 0; i < 256; ++i) {
            in[i * 2] = 0.6f;
            in[i * 2 + 1] = 0.2f;
        }
        CHECK(std::abs(pipeline.PushCapture(reinterpret_cast<const BYTE*>(in.data()), 256, false) - 0.6f) < 0.0001f);
        std::vector<float> out(256, 0.0f);
        CHECK(pipeline.PullRender(reinterpret_cast<BYTE*>(out.data()), 128, 1.0f, false) == 128);
        CHECK(std::abs(out[64] - 0.4f) < 0.001f);
    }
    return true;
}

bool TestUiMetricsVolumeAndMeter() {
    // Volume slider ergonomic non-linear mapping boundaries.
    CHECK(std::abs(ui::VolumeToSliderFraction(0) - 0.0f) < 0.0001f);
    CHECK(std::abs(ui::VolumeToSliderFraction(50) - 0.25f) < 0.0001f);
    CHECK(std::abs(ui::VolumeToSliderFraction(100) - 0.5f) < 0.0001f);
    CHECK(std::abs(ui::VolumeToSliderFraction(450) - 0.75f) < 0.0001f);
    CHECK(std::abs(ui::VolumeToSliderFraction(800) - 1.0f) < 0.0001f);
    CHECK(std::abs(ui::VolumeToSliderFraction(-50) - 0.0f) < 0.0001f);
    CHECK(std::abs(ui::VolumeToSliderFraction(999) - 1.0f) < 0.0001f);

    // Round trip across full range.
    const int samples[] = {0, 15, 50, 100, 125, 250, 450, 600, 800};
    for (int v : samples) {
        const int back = ui::SliderFractionToVolume(ui::VolumeToSliderFraction(v), false);
        CHECK(back == v);
    }

    // Center unity snapping around 0.5.
    CHECK(ui::SliderFractionToVolume(0.485f, true) == 100);
    CHECK(ui::SliderFractionToVolume(0.515f, true) == 100);
    CHECK(ui::SliderFractionToVolume(0.45f, true) != 100);
    CHECK(ui::SliderFractionToVolume(0.55f, true) != 100);

    // Meter dB mapping boundaries.
    CHECK(ui::PeakToMeterLevel(0.0f) == 0.0f);
    CHECK(ui::PeakToMeterLevel(0.00001f) == 0.0f);
    CHECK(std::abs(ui::PeakToMeterLevel(1.0f) - 1.0f) < 0.0001f);
    CHECK(std::abs(ui::PeakToMeterLevel(2.0f) - 1.0f) < 0.0001f);
    CHECK(ui::PeakToMeterLevel(0.5f) > 0.85f && ui::PeakToMeterLevel(0.5f) < 0.92f);
    return true;
}

using TestFunction = bool (*)();
struct NamedTest {
    const char* name;
    TestFunction run;
};
} // namespace

int main() {
    const NamedTest tests[] = {
        {"settings round trip and clamping", TestSettingsRoundTripAndClamping},
        {"192 to 48 kHz across packets", TestHighRateResamplingAcrossPackets},
        {"ring buffer overflow and silence", TestRingBufferDropsOldestAndPadsSilence},
        {"soft clip boundaries", TestSoftClipPreservesNormalAndBoundsPeaks},
        {"noise gate transitions", TestNoiseGateClosesOpensAndBypassesSmoothly},
        {"pipeline recovers cleanly after loud shout", TestPipelineNoStickyAttenuationAfterLoudShout},
        {"pipeline discontinuity and underrun re-prime", TestPipelineDiscontinuityAndUnderrunReprime},
        {"pipeline channel mixing and silent flag", TestPipelineChannelMixingAndSilentFlag},
        {"UI metrics volume mapping and meter curve", TestUiMetricsVolumeAndMeter},
    };
    int failures = 0;
    for (const auto& test : tests) {
        if (test.run()) {
            std::printf("[PASS] %s\n", test.name);
        } else {
            std::printf("[FAIL] %s\n", test.name);
            ++failures;
        }
    }
    std::printf("%zu tests, %d failed\n", std::size(tests), failures);
    return failures == 0 ? 0 : 1;
}
