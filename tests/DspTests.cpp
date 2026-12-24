#include "dsp/BiquadFilter.h"
#include "dsp/DspPresets.h"
#include "dsp/NoiseGate.h"
#include "dsp/SoftLimiter.h"
#include "dsp/StreamPool.h"
#include "dsp/VoiceChain.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <thread>
#include <vector>

using namespace ts3ve::dsp;

namespace {

int g_failures = 0;

void Check(bool cond, const char* msg) {
    if (!cond) {
        std::fprintf(stderr, "FAIL: %s\n", msg);
        ++g_failures;
    }
}

float ComputeRms(const std::vector<float>& samples, std::size_t start = 0) {
    if (start >= samples.size()) {
        return 0.0f;
    }
    double sum = 0.0;
    const std::size_t n = samples.size() - start;
    for (std::size_t i = start; i < samples.size(); ++i) {
        sum += static_cast<double>(samples[i]) * static_cast<double>(samples[i]);
    }
    return static_cast<float>(std::sqrt(sum / static_cast<double>(n)));
}

float MeasureFilterGainDb(BiquadFilter& filter, float freqHz, double sr) {
    filter.Reset();
    const int total = 4800; // 100 ms
    const int skip = 2400;
    std::vector<float> out(static_cast<std::size_t>(total));
    constexpr float amp = 0.5f;
    for (int i = 0; i < total; ++i) {
        const float x = amp * std::sin(2.0f * kPi * freqHz * static_cast<float>(i) / static_cast<float>(sr));
        out[static_cast<std::size_t>(i)] = filter.ProcessSample(x, 0);
    }
    const float rmsIn = amp / std::sqrt(2.0f);
    const float rmsOut = ComputeRms(out, static_cast<std::size_t>(skip));
    return LinearToDb(rmsOut) - LinearToDb(rmsIn);
}

void TestBiquadResponses() {
    BiquadFilter hpf;
    hpf.SetHighPass(48000.0, 100.0f);
    const float hpf40 = MeasureFilterGainDb(hpf, 40.0f, 48000.0);
    const float hpf1000 = MeasureFilterGainDb(hpf, 1000.0f, 48000.0);
    Check(hpf40 < -12.0f, "HPF 100 Hz should attenuate 40 Hz by > 12 dB");
    Check(std::abs(hpf1000) < 0.5f, "HPF 100 Hz should pass 1 kHz transparently");

    BiquadFilter clarity;
    clarity.SetPeakingEQ(48000.0, 3200.0f, 0.9f, 4.0f);
    const float c3200 = MeasureFilterGainDb(clarity, 3200.0f, 48000.0);
    const float c200 = MeasureFilterGainDb(clarity, 200.0f, 48000.0);
    Check(c3200 > 3.2f && c3200 < 4.8f, "Clarity EQ +4 dB should boost 3.2 kHz near +4 dB");
    Check(std::abs(c200) < 0.5f, "Clarity EQ at 3.2 kHz should leave 200 Hz near 0 dB");

    BiquadFilter deMud;
    deMud.SetPeakingEQ(48000.0, 280.0f, 1.1f, -5.0f);
    const float m280 = MeasureFilterGainDb(deMud, 280.0f, 48000.0);
    Check(m280 < -4.2f && m280 > -5.8f, "De-Mud EQ -5 dB should cut 280 Hz near -5 dB");
}

void TestNoiseGate() {
    NoiseGate gate;
    gate.Configure(48000.0, -45.0f, -20.0f);
    gate.Reset();

    // Feed quiet noise (-60 dBFS) for 300 ms.
    const float quietAmp = DbToLinear(-60.0f);
    float gain = 1.0f;
    for (int i = 0; i < 14400; ++i) {
        gain = gate.ProcessEnvelope(quietAmp);
    }
    Check(LinearToDb(gain) < -18.0f, "Noise gate should attenuate -60 dBFS noise toward -20 dB");

    // Feed speech (-18 dBFS) for 50 ms.
    const float loudAmp = DbToLinear(-18.0f);
    for (int i = 0; i < 2400; ++i) {
        gain = gate.ProcessEnvelope(loudAmp);
    }
    Check(LinearToDb(gain) > -0.5f, "Noise gate should open fully for -18 dBFS speech");
}

void TestAutoLeveler() {
    // Quiet speech (-34 dBFS) should be boosted toward -20 dBFS.
    {
        AutoLeveler agc;
        agc.Configure(48000.0, -20.0f, 12.0f, -16.0f, -50.0f);
        const float quietAmp = DbToLinear(-34.0f) * std::sqrt(2.0f);
        float lastGain = 1.0f;
        for (int i = 0; i < 48000 * 2; ++i) {
            const float x = quietAmp * std::sin(2.0f * kPi * 440.0f * static_cast<float>(i) / 48000.0f);
            lastGain = agc.ProcessPower(x * x);
        }
        Check(LinearToDb(lastGain) > 9.0f, "AutoLeveler should boost quiet -34 dBFS speech by > 9 dB");
    }

    // Loud speech (-6 dBFS) should be cut strongly toward -20 dBFS.
    {
        AutoLeveler agc;
        agc.Configure(48000.0, -20.0f, 12.0f, -16.0f, -50.0f);
        const float loudAmp = DbToLinear(-6.0f) * std::sqrt(2.0f);
        float lastGain = 1.0f;
        for (int i = 0; i < 48000; ++i) {
            const float x = loudAmp * std::sin(2.0f * kPi * 440.0f * static_cast<float>(i) / 48000.0f);
            lastGain = agc.ProcessPower(x * x);
        }
        Check(LinearToDb(lastGain) < -10.0f, "AutoLeveler should cut loud -6 dBFS speech by > 10 dB");
    }

    // Silence/hiss (-65 dBFS) must NOT be boosted.
    {
        AutoLeveler agc;
        agc.Configure(48000.0, -20.0f, 12.0f, -16.0f, -50.0f);
        const float hissAmp = DbToLinear(-65.0f);
        float lastGain = 1.0f;
        for (int i = 0; i < 48000 * 2; ++i) {
            lastGain = agc.ProcessPower(hissAmp * hissAmp);
        }
        Check(std::abs(LinearToDb(lastGain)) < 0.2f, "AutoLeveler must NOT boost silence/hiss");
    }
}

void TestSoftLimiter() {
    SoftLimiter lim;
    lim.Configure(48000.0, -1.0f);
    lim.Reset();

    const float ceilLin = lim.CeilingLinear();
    float maxOut = 0.0f;
    for (int i = 0; i < 2000; ++i) {
        const float huge = (i % 2 == 0) ? 5.0f : -5.0f;
        const float g = lim.ComputeGain(std::abs(huge));
        const float y = lim.SoftClip(huge * g);
        maxOut = std::max(maxOut, std::abs(y));
        Check(std::isfinite(y), "SoftLimiter output must always be finite");
    }
    Check(maxOut <= ceilLin + 1.0e-5f, "SoftLimiter must never exceed ceiling");

    // Verify linearity below knee.
    const float small = 0.25f;
    Check(std::abs(lim.SoftClip(small) - small) < 1.0e-6f, "SoftLimiter must be linear below knee");
}

void TestVoiceChainSafetyAndModes() {
    VoiceChain chain(48000.0);
    EnhancerParams params = GetPresetParams(PresetId::Clarity);

    // NaN / Inf / subnormal sanitization.
    std::vector<float> bad = {
        std::numeric_limits<float>::quiet_NaN(),
        std::numeric_limits<float>::infinity(),
        -std::numeric_limits<float>::infinity(),
        1.0e-35f,
        -1.0e-35f,
        0.5f,
        -0.5f,
        0.0f
    };
    chain.ProcessFloat(bad.data(), 4, 2, params, 100);
    for (float s : bad) {
        Check(std::isfinite(s), "VoiceChain must sanitize NaN/Inf inputs");
    }

    // Extreme PCM16 values (-32768 and 32767) must never wrap.
    std::vector<std::int16_t> extremes(960 * 2);
    for (std::size_t i = 0; i < extremes.size(); ++i) {
        extremes[i] = (i % 2 == 0) ? static_cast<std::int16_t>(-32768) : static_cast<std::int16_t>(32767);
    }
    chain.ProcessPcm16(extremes.data(), 960, 2, params, 200);
    const float ceilPcm = DbToLinear(-1.0f) * 32768.0f + 4.0f;
    for (std::int16_t s : extremes) {
        Check(std::abs(static_cast<int>(s)) <= ceilPcm, "VoiceChain PCM16 must respect limiter ceiling");
    }

    // Full bypass must pass signal unmodified after ramp completes.
    VoiceChain bypassChain(48000.0);
    EnhancerParams bp = GetPresetParams(PresetId::Studio);
    bp.bypass = true;
    std::vector<std::int16_t> warmup(960, 1000);
    bypassChain.ProcessPcm16(warmup.data(), 960, 1, bp, 300); // 20 ms > 5 ms ramp
    std::vector<std::int16_t> dryRef(960);
    for (int i = 0; i < 960; ++i) {
        dryRef[static_cast<std::size_t>(i)] = static_cast<std::int16_t>(8000.0f * std::sin(2.0f * kPi * 500.0f * i / 48000.0f));
    }
    auto testBuf = dryRef;
    bypassChain.ProcessPcm16(testBuf.data(), 960, 1, bp, 320);
    int maxDiff = 0;
    for (std::size_t i = 0; i < dryRef.size(); ++i) {
        maxDiff = std::max(maxDiff, std::abs(static_cast<int>(testBuf[i]) - static_cast<int>(dryRef[i])));
    }
    Check(maxDiff <= 1, "Bypassed VoiceChain must preserve input samples within 1 LSB");

    // Zero / invalid arguments must safely no-op.
    chain.ProcessPcm16(nullptr, 100, 1, params);
    chain.ProcessPcm16(testBuf.data(), 0, 1, params);
    chain.ProcessPcm16(testBuf.data(), 100, 0, params);
    chain.ProcessPcm16(testBuf.data(), 100, 99, params);
}

void TestStreamPoolConcurrencyAndBenchmark() {
    StreamPool pool(48000.0);
    const int slot = pool.BindOrUpdateSlot(1, 42, GetPresetParams(PresetId::Natural));
    Check(slot >= 0, "StreamPool should bind valid client slot");

    std::atomic<bool> stop{false};
    std::thread writer([&]() {
        std::uint64_t iter = 0;
        while (!stop.load(std::memory_order_relaxed)) {
            const auto preset = static_cast<PresetId>(iter % 5);
            EnhancerParams p = GetPresetParams(preset);
            p.clarityGainDb = static_cast<float>((iter % 10) - 3);
            pool.UpdateSlotParams(slot, p);
            pool.SetGlobalState(true, (iter % 17) == 0);
            ++iter;
        }
    });

    std::vector<std::int16_t> frame(960); // 20 ms at 48 kHz
    for (int i = 0; i < 960; ++i) {
        frame[static_cast<std::size_t>(i)] = static_cast<std::int16_t>(5000.0f * std::sin(2.0f * kPi * 300.0f * i / 48000.0f));
    }

    const int iterations = 1000; // 20 seconds of audio!
    const auto t0 = std::chrono::steady_clock::now();
    int processedCount = 0;
    for (int i = 0; i < iterations; ++i) {
        auto copy = frame;
        if (pool.ProcessPlaybackPcm16(1, 42, copy.data(), 960, 1, static_cast<std::uint64_t>(i * 20))) {
            ++processedCount;
        }
    }
    const auto t1 = std::chrono::steady_clock::now();
    stop.store(true, std::memory_order_relaxed);
    writer.join();

    const double elapsedMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
    const double audioMs = static_cast<double>(iterations) * 20.0;
    const double cpuPct = (elapsedMs / audioMs) * 100.0;
    std::printf("INFO: Processed 20s audio (1000 x 960 mono frames) in %.2f ms (%.3f%% of 1 core), hits=%d\n",
                elapsedMs, cpuPct, processedCount);

    Check(processedCount == iterations, "StreamPool must hit bound slot 100% of frames under parameter writer contention");
    Check(elapsedMs < 2000.0, "DSP benchmark must stay well below real-time budget");

    const MeterSnapshot m = pool.GetSlotMeters(slot);
    Check(m.processedFrames > 0, "MeterSnapshot processedFrames should advance");

    pool.UnbindSlot(1, 42);
    Check(!pool.IsSlotActive(slot), "UnbindSlot should deactivate slot");
}

} // namespace

int main() {
    TestBiquadResponses();
    TestNoiseGate();
    TestAutoLeveler();
    TestSoftLimiter();
    TestVoiceChainSafetyAndModes();
    TestStreamPoolConcurrencyAndBenchmark();

    if (g_failures == 0) {
        std::printf("ALL DSP TESTS PASSED.\n");
        return EXIT_SUCCESS;
    }
    std::fprintf(stderr, "%d DSP TEST(S) FAILED.\n", g_failures);
    return EXIT_FAILURE;
}
