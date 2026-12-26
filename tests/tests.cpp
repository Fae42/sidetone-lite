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

std::vector<float> MakeSine(
    size_t frames,
    uint32_t sampleRate,
    float freqHz,
    float amplitude,
    float dcOffset = 0.0f,
    size_t startSample = 0) {
    constexpr double kTwoPi = 6.28318530717958647692;
    std::vector<float> out(frames);
    for (size_t i = 0; i < frames; ++i) {
        const double phase = kTwoPi * static_cast<double>(freqHz) *
            static_cast<double>(startSample + i) / static_cast<double>(sampleRate);
        out[i] = dcOffset + amplitude * static_cast<float>(std::sin(phase));
    }
    return out;
}

float MaxAbsRange(const std::vector<float>& samples, size_t start, size_t count) {
    float peak = 0.0f;
    const size_t end = std::min(samples.size(), start + count);
    for (size_t i = start; i < end; ++i) {
        peak = std::max(peak, std::abs(samples[i]));
    }
    return peak;
}

bool TestSettingsRoundTripAndClamping() {
    ConfigCleanup cleanup;

    // Missing file returns defaults.
    const settings::AppSettings defaults = settings::LoadSettings();
    CHECK(defaults.inputId.empty());
    CHECK(defaults.volumePercent == 50);
    CHECK(!defaults.noiseGate);
    CHECK(defaults.gateThresholdDb == -50);

    // Full save & load round trip (including negative gate threshold dB).
    settings::SaveSettings({L"device-test-id", 135, true, -50});
    const settings::AppSettings loaded = settings::LoadSettings();
    CHECK(loaded.inputId == L"device-test-id");
    CHECK(loaded.volumePercent == 135);
    CHECK(loaded.noiseGate);
    CHECK(loaded.gateThresholdDb == -50);

    // Boundary negative values round trip cleanly (-60 and -24).
    settings::SaveSettings({L"", 100, true, -60});
    CHECK(settings::LoadSettings().gateThresholdDb == -60);
    settings::SaveSettings({L"", 100, true, -24});
    CHECK(settings::LoadSettings().gateThresholdDb == -24);

    // Empty inputId does not erase previously saved LastInputId; volume clamps to [0, 800]
    // and gateThresholdDb clamps to [-60, -24].
    settings::SaveSettings({L"", 999, false, 10});
    const settings::AppSettings clampedHigh = settings::LoadSettings();
    CHECK(clampedHigh.inputId == L"device-test-id");
    CHECK(clampedHigh.volumePercent == 800);
    CHECK(!clampedHigh.noiseGate);
    CHECK(clampedHigh.gateThresholdDb == -24);

    settings::SaveSettings({L"", -42, true, -99});
    const settings::AppSettings clampedLow = settings::LoadSettings();
    CHECK(clampedLow.inputId == L"device-test-id");
    CHECK(clampedLow.volumePercent == 0);
    CHECK(clampedLow.noiseGate);
    CHECK(clampedLow.gateThresholdDb == -60);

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

    // Quiet voice-band floor (-60 dBFS) closes cleanly to exact 0.0f.
    std::vector<float> quiet = MakeSine(24000, 48000, 400.0f, 0.001f);
    gate.Process(quiet.data(), quiet.size(), true);
    CHECK(MaxAbsRange(quiet, quiet.size() - 480, 480) == 0.0f);

    // Normal speech-band sine opens quickly and passes full amplitude.
    std::vector<float> voice = MakeSine(4800, 48000, 400.0f, 0.2f);
    gate.Process(voice.data(), voice.size(), true);
    CHECK(MaxAbsRange(voice, voice.size() - 480, 480) > 0.18f);

    // Disabled gate transparently bypasses even constant DC.
    std::vector<float> bypass(4800, 0.2f);
    gate.Process(bypass.data(), bypass.size(), false);
    CHECK(bypass.back() > 0.199f);
    return true;
}

bool TestNoiseGateRejectsDcOffsetAndLowRumble() {
    // (a) RAW DC offset (0.02f constant) is rejected and gate closes to exact 0.0f.
    {
        NoiseGate gate;
        gate.Reset(48000, 2);
        std::vector<float> dc(28800 * 2, 0.02f); // 600 ms stereo DC
        gate.Process(dc.data(), 28800, true);
        CHECK(MaxAbsRange(dc, dc.size() - 960, 960) == 0.0f);

        // Verify DC blocker removes DC offset even while gate is open on speech + DC.
        std::vector<float> voiceMono = MakeSine(9600, 48000, 400.0f, 0.2f, 0.02f);
        std::vector<float> voiceStereo(9600 * 2);
        for (size_t i = 0; i < 9600; ++i) {
            voiceStereo[i * 2] = voiceMono[i];
            voiceStereo[i * 2 + 1] = voiceMono[i];
        }
        gate.Process(voiceStereo.data(), 9600, true);
        CHECK(MaxAbsRange(voiceStereo, voiceStereo.size() - 960, 960) > 0.18f);
        // Average over an integer number of 400 Hz cycles (120 samples/cycle * 8 = 960) must be near 0.
        double meanL = 0.0;
        for (size_t i = 9600 - 960; i < 9600; ++i) {
            meanL += voiceStereo[i * 2];
        }
        meanL /= 960.0;
        CHECK(std::abs(meanL) < 0.002);
    }

    // (b) Low-frequency rumble (30 Hz) is rejected by the 100 Hz sidechain HPF:
    //     - At default -50 dBFS: 30 Hz at 0.008f (-45 dBFS RMS pre-HPF, 5 dB above threshold)
    //       is attenuated to ~-56 dBFS by the HPF and closes to exact 0.0f.
    //     - At -36 dBFS: 30 Hz at 0.02f (-37 dBFS RMS pre-HPF) closes to exact 0.0f.
    {
        NoiseGate gate;
        gate.Reset(48000, 1);
        std::vector<float> rumbleDefault = MakeSine(28800, 48000, 30.0f, 0.008f); // 600 ms
        gate.Process(rumbleDefault.data(), rumbleDefault.size(), true);
        CHECK(MaxAbsRange(rumbleDefault, rumbleDefault.size() - 1600, 1600) == 0.0f);

        gate.Reset(48000, 1);
        gate.SetThresholdDb(-36.0f);
        std::vector<float> rumbleHigh = MakeSine(28800, 48000, 30.0f, 0.02f); // 600 ms
        gate.Process(rumbleHigh.data(), rumbleHigh.size(), true);
        CHECK(MaxAbsRange(rumbleHigh, rumbleHigh.size() - 1600, 1600) == 0.0f);
    }
    return true;
}

bool TestNoiseGateRejectsIsolatedSpikes() {
    // Default -50 dBFS: isolated 0.03f spikes (-30.5 dBFS peak, ~20 dB above threshold!)
    // every 40 ms do not falsely open the RMS detector.
    {
        NoiseGate gate;
        gate.Reset(48000, 1);
        std::vector<float> silence(24000, 0.0f);
        gate.Process(silence.data(), silence.size(), true);
        CHECK(MaxAbsRange(silence, silence.size() - 480, 480) == 0.0f);

        std::vector<float> spikes(48000, 0.0f);
        for (size_t i = 0; i < spikes.size(); i += 1920) {
            spikes[i] = 0.03f;
        }
        gate.Process(spikes.data(), spikes.size(), true);
        CHECK(MaxAbsRange(spikes, 0, spikes.size()) == 0.0f);
    }

    // Raised -36 dBFS: isolated 0.15f spikes every 40 ms do not falsely open the RMS detector.
    {
        NoiseGate gate;
        gate.Reset(48000, 1);
        gate.SetThresholdDb(-36.0f);
        std::vector<float> silence(24000, 0.0f);
        gate.Process(silence.data(), silence.size(), true);
        CHECK(MaxAbsRange(silence, silence.size() - 480, 480) == 0.0f);

        std::vector<float> spikes(48000, 0.0f);
        for (size_t i = 0; i < spikes.size(); i += 1920) {
            spikes[i] = 0.15f;
        }
        gate.Process(spikes.data(), spikes.size(), true);
        CHECK(MaxAbsRange(spikes, 0, spikes.size()) == 0.0f);
    }
    return true;
}

bool TestNoiseGateHysteresisAndHold() {
    NoiseGate gate;
    gate.Reset(48000, 1);

    // Close gate initially.
    std::vector<float> silence(24000, 0.0f);
    gate.Process(silence.data(), silence.size(), true);
    CHECK(MaxAbsRange(silence, silence.size() - 480, 480) == 0.0f);

    // At 400 Hz (100 Hz HPF gain ~0.970):
    // - amp 0.00326 -> detector RMS ~0.00224 (-53 dBFS, between -56 close and -50 open)
    // - amp 0.00730 -> detector RMS ~0.00501 (-46 dBFS, soft speech above -50 open)
    // - amp 0.00145 -> detector RMS ~0.00100 (-60 dBFS, below -56 close)
    constexpr float kMidDefaultAmp = 0.00326f;
    constexpr float kSoftSpeechAmp = 0.00730f;
    constexpr float kQuietFloorAmp = 0.00145f;
    size_t samplePos = 0;

    // 1. While closed at default -50/-56 dBFS, -53 dBFS must NOT open the gate.
    std::vector<float> midClosed = MakeSine(9600, 48000, 400.0f, kMidDefaultAmp, 0.0f, samplePos);
    samplePos += midClosed.size();
    gate.Process(midClosed.data(), midClosed.size(), true);
    CHECK(MaxAbsRange(midClosed, 0, midClosed.size()) == 0.0f);

    // 2. Soft speech (-46 dBFS) opens cleanly at default -50 dBFS threshold.
    std::vector<float> softSpeech = MakeSine(4800, 48000, 400.0f, kSoftSpeechAmp, 0.0f, samplePos);
    samplePos += softSpeech.size();
    gate.Process(softSpeech.data(), softSpeech.size(), true);
    CHECK(MaxAbsRange(softSpeech, softSpeech.size() - 480, 480) > 0.0065f);

    // 3. Dropping to -53 dBFS keeps the gate open via hysteresis well beyond 140 ms hold (400 ms).
    std::vector<float> midOpen = MakeSine(19200, 48000, 400.0f, kMidDefaultAmp, 0.0f, samplePos);
    samplePos += midOpen.size();
    gate.Process(midOpen.data(), midOpen.size(), true);
    CHECK(MaxAbsRange(midOpen, midOpen.size() - 480, 480) > 0.0028f);

    // 4. Dropping to -60 dBFS (below -56 close): stays open during 140 ms hold, then closes to 0.0f.
    std::vector<float> holdPart = MakeSine(4800, 48000, 400.0f, kQuietFloorAmp, 0.0f, samplePos); // 100 ms
    samplePos += holdPart.size();
    gate.Process(holdPart.data(), holdPart.size(), true);
    CHECK(MaxAbsRange(holdPart, holdPart.size() - 480, 480) > 0.0011f);

    std::vector<float> closePart = MakeSine(24000, 48000, 400.0f, kQuietFloorAmp, 0.0f, samplePos); // +500 ms
    samplePos += closePart.size();
    gate.Process(closePart.data(), closePart.size(), true);
    CHECK(MaxAbsRange(closePart, closePart.size() - 480, 480) == 0.0f);

    // 5. Dynamic threshold raise via SetThresholdDb(-36.0f):
    //    -46 dBFS soft speech must now stay CLOSED, while -30 dBFS opens and -39 dBFS stays open.
    gate.SetThresholdDb(-36.0f);
    std::vector<float> softBlocked = MakeSine(9600, 48000, 400.0f, kSoftSpeechAmp, 0.0f, samplePos);
    samplePos += softBlocked.size();
    gate.Process(softBlocked.data(), softBlocked.size(), true);
    CHECK(MaxAbsRange(softBlocked, 0, softBlocked.size()) == 0.0f);

    std::vector<float> loudSpeech = MakeSine(4800, 48000, 400.0f, 0.05f, 0.0f, samplePos);
    samplePos += loudSpeech.size();
    gate.Process(loudSpeech.data(), loudSpeech.size(), true);
    CHECK(MaxAbsRange(loudSpeech, loudSpeech.size() - 480, 480) > 0.045f);

    std::vector<float> mid39Open = MakeSine(19200, 48000, 400.0f, 0.01636f, 0.0f, samplePos);
    gate.Process(mid39Open.data(), mid39Open.size(), true);
    CHECK(MaxAbsRange(mid39Open, mid39Open.size() - 480, 480) > 0.014f);
    return true;
}

bool TestPipelineNoStickyAttenuationAfterLoudShout() {
    const PcmFormat format{SampleKind::Float32, 48000, 1};
    AudioPipeline pipeline;
    pipeline.Configure(format, format, 240, 1.0f);

    size_t samplePos = 0;

    // Push normal speech (400 Hz sine, 0.25 amplitude) and verify priming + unity output.
    const std::vector<float> normalInit = MakeSine(480, 48000, 400.0f, 0.25f, 0.0f, samplePos);
    samplePos += normalInit.size();
    std::vector<float> rendered(480, 0.0f);
    const float peakNormal = pipeline.PushCapture(
        reinterpret_cast<const BYTE*>(normalInit.data()), normalInit.size(), false);
    CHECK(std::abs(peakNormal - 0.25f) < 0.002f);
    CHECK(pipeline.IsPrimed() == false);
    const size_t readNormal = pipeline.PullRender(
        reinterpret_cast<BYTE*>(rendered.data()), 240, 1.0f, false);
    CHECK(readNormal == 240);
    CHECK(pipeline.IsPrimed());
    CHECK(std::abs(MaxAbsRange(rendered, 0, 240) - 0.25f) < 0.005f);

    // Push an extreme loud shout (4.0f amplitude 400 Hz sine) — soft clipper must bound output without latching gain down.
    const std::vector<float> shoutInit = MakeSine(480, 48000, 400.0f, 4.0f, 0.0f, samplePos);
    samplePos += shoutInit.size();
    const float peakShout = pipeline.PushCapture(
        reinterpret_cast<const BYTE*>(shoutInit.data()), shoutInit.size(), false);
    CHECK(std::abs(peakShout - 4.0f) < 0.02f);
    for (int i = 0; i < 4; ++i) {
        pipeline.PullRender(reinterpret_cast<BYTE*>(rendered.data()), 240, 1.0f, true);
        const std::vector<float> shoutChunk = MakeSine(240, 48000, 400.0f, 4.0f, 0.0f, samplePos);
        samplePos += shoutChunk.size();
        pipeline.PushCapture(reinterpret_cast<const BYTE*>(shoutChunk.data()), 240, false);
    }
    CHECK(std::abs(MaxAbsRange(rendered, 0, 240) - 1.0f) < 0.005f);

    // Immediately return to normal speech (0.25f amplitude 400 Hz sine) — drain buffered shout
    // chunks and let the 20 Hz DC blocker settle; output must recover to full 0.25f.
    for (int i = 0; i < 16; ++i) {
        const std::vector<float> normalChunk = MakeSine(240, 48000, 400.0f, 0.25f, 0.0f, samplePos);
        samplePos += normalChunk.size();
        pipeline.PushCapture(reinterpret_cast<const BYTE*>(normalChunk.data()), 240, false);
        pipeline.PullRender(reinterpret_cast<BYTE*>(rendered.data()), 240, 1.0f, true);
    }
    CHECK(std::abs(MaxAbsRange(rendered, 0, 240) - 0.25f) < 0.005f);
    CHECK(std::abs(pipeline.CurrentGain() - 1.0f) < 0.0001f);
    return true;
}

bool TestPipelinePostGateMeterPeak() {
    const PcmFormat format{SampleKind::Float32, 48000, 1};
    AudioPipeline pipeline;
    pipeline.Configure(format, format, 240, 4.0f);

    std::vector<float> rendered(240, 0.0f);
    float postGatePeak = -1.0f;

    // 1. Feed RAW DC offset (0.02f) with noise gate ON and 400% gain boost for 600 ms.
    //    Post-gate peak must drop cleanly to exact 0.0f once the gate closes.
    const std::vector<float> dcChunk(240, 0.02f);
    pipeline.PushCapture(reinterpret_cast<const BYTE*>(dcChunk.data()), 240, false);
    for (int i = 0; i < 120; ++i) { // 120 * 5 ms = 600 ms
        pipeline.PushCapture(reinterpret_cast<const BYTE*>(dcChunk.data()), 240, false);
        pipeline.PullRender(reinterpret_cast<BYTE*>(rendered.data()), 240, 4.0f, true, &postGatePeak);
    }
    CHECK(postGatePeak == 0.0f);
    CHECK(MaxAbsRange(rendered, 0, 240) == 0.0f);

    // 2. Feed real 400 Hz speech at 0.15f amplitude with 400% boost.
    //    outPostGatePeak must reflect pre-gain speech (~0.15f), while output is boosted (~0.60f).
    size_t samplePos = 0;
    for (int i = 0; i < 20; ++i) { // 100 ms
        const std::vector<float> speech = MakeSine(240, 48000, 400.0f, 0.15f, 0.0f, samplePos);
        samplePos += speech.size();
        pipeline.PushCapture(reinterpret_cast<const BYTE*>(speech.data()), 240, false);
        pipeline.PullRender(reinterpret_cast<BYTE*>(rendered.data()), 240, 4.0f, true, &postGatePeak);
    }
    CHECK(postGatePeak > 0.13f && postGatePeak < 0.17f);
    CHECK(MaxAbsRange(rendered, 0, 240) > 0.55f);

    // 3. Return to RAW DC silence for 600 ms — meter drops back to exact 0.0f.
    for (int i = 0; i < 120; ++i) {
        pipeline.PushCapture(reinterpret_cast<const BYTE*>(dcChunk.data()), 240, false);
        pipeline.PullRender(reinterpret_cast<BYTE*>(rendered.data()), 240, 4.0f, true, &postGatePeak);
    }
    CHECK(postGatePeak == 0.0f);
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

    // Smooth easing function boundaries & monotonic ease-out curve.
    CHECK(ui::EaseOutCubic(-0.5f) == 0.0f);
    CHECK(ui::EaseOutCubic(0.0f) == 0.0f);
    CHECK(std::abs(ui::EaseOutCubic(0.5f) - 0.875f) < 0.0001f);
    CHECK(ui::EaseOutCubic(1.0f) == 1.0f);
    CHECK(ui::EaseOutCubic(2.0f) == 1.0f);
    CHECK(ui::EaseOutCubic(0.25f) < ui::EaseOutCubic(0.5f) && ui::EaseOutCubic(0.5f) < ui::EaseOutCubic(0.75f));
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
        {"noise gate rejects DC offset and 30Hz rumble", TestNoiseGateRejectsDcOffsetAndLowRumble},
        {"noise gate rejects isolated spikes", TestNoiseGateRejectsIsolatedSpikes},
        {"noise gate dual-threshold hysteresis and hold", TestNoiseGateHysteresisAndHold},
        {"pipeline recovers cleanly after loud shout", TestPipelineNoStickyAttenuationAfterLoudShout},
        {"pipeline post-gate meter peak", TestPipelinePostGateMeterPeak},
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
