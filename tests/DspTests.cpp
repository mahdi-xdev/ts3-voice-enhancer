#include "dsp/BiquadFilter.h"
#include "dsp/DeEsser.h"
#include "dsp/DspPresets.h"
#include "dsp/NoiseGate.h"
#include "dsp/SoftLimiter.h"
#include "dsp/SpectralDenoiser.h"
#include "dsp/StreamPool.h"
#include "dsp/VoiceChain.h"
#include "dsp/VoiceCompressor.h"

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

    // Closed noise gate must lock out AutoLeveler boost even if noise exceeds activityFloor.
    {
        AutoLeveler agc;
        agc.Configure(48000.0, -18.0f, 12.0f, -16.0f, -50.0f);
        const float loudNoiseAmp = DbToLinear(-32.0f);
        float lastGain = 1.0f;
        for (int i = 0; i < 48000 * 2; ++i) {
            lastGain = agc.ProcessPower(loudNoiseAmp * loudNoiseAmp, /*gateOpen=*/false);
        }
        Check(std::abs(LinearToDb(lastGain)) < 0.2f, "AutoLeveler must NOT boost when NoiseGate is closed");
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

    // Verify lookahead mode catches sudden impulse burst cleanly without exceeding ceiling.
    SoftLimiter laLim;
    laLim.Configure(48000.0, -1.0f, 2.0f);
    Check(laLim.LookaheadFrames() == 96, "Lookahead limiter should buffer 96 frames at 2 ms / 48 kHz");
    float laMax = 0.0f;
    for (int i = 0; i < 600; ++i) {
        float sample = (i >= 200 && i < 240) ? 3.5f : 0.1f;
        laLim.ProcessFrame(&sample, 1);
        laMax = std::max(laMax, std::abs(sample));
        Check(std::isfinite(sample), "Lookahead limiter output must remain finite");
    }
    Check(laMax <= laLim.CeilingLinear() + 1.0e-5f, "Lookahead limiter must never exceed ceiling");
}

void TestStudioModules() {
    // Low-Shelf Warmth EQ
    BiquadFilter shelf;
    shelf.SetLowShelf(48000.0, 130.0f, 0.7071f, 3.0f);
    const float s60 = MeasureFilterGainDb(shelf, 60.0f, 48000.0);
    const float s2000 = MeasureFilterGainDb(shelf, 2000.0f, 48000.0);
    Check(s60 > 2.0f && s60 < 3.8f, "Warmth low-shelf +3 dB should boost 60 Hz");
    Check(std::abs(s2000) < 0.4f, "Warmth low-shelf should leave 2 kHz neutral");

    // VoiceCompressor gain reduction on loud signal vs quiet signal
    VoiceCompressor comp;
    comp.Configure(48000.0, -20.0f, 4.0f, 0.0f, 6.0f, 5.0f, 100.0f);
    comp.Reset();
    const float loudAmp = DbToLinear(-8.0f);
    for (int i = 0; i < 4800; ++i) {
        (void)comp.ProcessEnvelope(loudAmp);
    }
    Check(comp.LastGainReductionDb() < -6.0f, "Compressor should apply > 6 dB GR on -8 dBFS signal at -20 dB/4:1");

    // De-Esser attenuates harsh 6.2 kHz sibilance much more than 400 Hz vowel
    DeEsser deEsser;
    deEsser.Configure(48000.0, -28.0f, -9.0f, 6200.0f);
    auto measureDeEss = [&](float freqHz) {
        deEsser.Reset();
        std::vector<float> buf(9600);
        constexpr float amp = 0.25f; // ~ -12 dBFS peak
        for (int i = 0; i < 9600; ++i) {
            float x = amp * std::sin(2.0f * kPi * freqHz * static_cast<float>(i) / 48000.0f);
            deEsser.ProcessFrame(&x, 1);
            buf[static_cast<std::size_t>(i)] = x;
        }
        return LinearToDb(ComputeRms(buf, 4800)) - LinearToDb(amp / std::sqrt(2.0f));
    };
    const float vowelGain = measureDeEss(400.0f);
    const float sibGain = measureDeEss(6200.0f);
    Check(std::abs(vowelGain) < 0.5f, "De-Esser must leave 400 Hz vocal body untouched");
    Check(sibGain < -4.0f, "De-Esser must attenuate strong 6.2 kHz sibilance by > 4 dB");

    // Low sample rate (8 kHz) Nyquist guard: De-Esser must safely bypass instead of corrupting audio.
    {
        DeEsser lowSrDeEss;
        lowSrDeEss.Configure(8000.0, -24.0f, -8.0f, 6200.0f);
        float s = 0.35f;
        lowSrDeEss.ProcessFrame(&s, 1);
        Check(std::isfinite(s) && std::abs(s - 0.35f) < 1.0e-6f, "De-Esser must safely bypass when centerHz >= Nyquist");
        Check(lowSrDeEss.LastReductionDb() == 0.0f, "Bypassed low-SR De-Esser must report 0 dB GR");
    }

    // Broadcast preset smoke test
    VoiceChain chain(48000.0);
    EnhancerParams bp = GetPresetParams(PresetId::Broadcast);
    std::vector<std::int16_t> speech(960 * 10);
    for (std::size_t i = 0; i < speech.size(); ++i) {
        speech[i] = static_cast<std::int16_t>(6000.0f * std::sin(2.0f * kPi * 260.0f * static_cast<float>(i) / 48000.0f));
    }
    chain.ProcessPcm16(speech.data(), static_cast<int>(speech.size()), 1, bp, 500);
    Check(chain.GetMeters().outputRmsDb > -30.0f, "Broadcast chain should produce healthy speech level");
}

void TestSpectralDenoiser() {
    // 1. Exact unity overlap-add reconstruction (latency = kFftSize = 512 samples).
    {
        SpectralDenoiser dn;
        dn.SetUnityTestMode(true);
        constexpr int kTotal = 4096;
        std::vector<float> in(kTotal), out(kTotal);
        for (int i = 0; i < kTotal; ++i) {
            const float t = static_cast<float>(i) / 48000.0f;
            in[static_cast<std::size_t>(i)] =
                0.35f * std::sin(2.0f * kPi * 320.0f * t)
                + 0.20f * std::sin(2.0f * kPi * 1450.0f * t)
                + 0.10f * std::cos(2.0f * kPi * 4200.0f * t);
            float s = in[static_cast<std::size_t>(i)];
            dn.ProcessFrame(&s, 1);
            out[static_cast<std::size_t>(i)] = s;
        }
        float maxErr = 0.0f;
        for (int i = 1024; i < kTotal; ++i) {
            const float err = std::abs(out[static_cast<std::size_t>(i)] - in[static_cast<std::size_t>(i - static_cast<int>(SpectralDenoiser::kFftSize))]);
            maxErr = std::max(maxErr, err);
        }
        Check(maxErr < 1.0e-4f, "SpectralDenoiser unity COLA reconstruction error must be < 1e-4");
    }

    // 2. Stationary broadband noise suppression + speech preservation.
    {
        SpectralDenoiser dn;
        dn.Configure(48000.0, 0.80f, -18.0f);

        // Deterministic LCG white noise generator (no <random> overhead).
        std::uint32_t rng = 0x12345678u;
        auto nextNoise = [&]() -> float {
            rng = rng * 1664525u + 1013904223u;
            const float u = static_cast<float>(rng >> 8) / static_cast<float>(1u << 24);
            return (u * 2.0f - 1.0f);
        };

        constexpr float kNoiseAmp = 0.05f;   // ~ -26 dBFS peak, -30.8 dBFS RMS
        constexpr float kSpeechAmp = 0.30f;  // ~ -10.5 dBFS peak
        constexpr int kNoiseWarmup = 24000;  // 0.5 s noise only (auto-learns floor)
        constexpr int kSpeechLen = 24000;    // 0.5 s speech + noise
        constexpr int kNoiseTail = 24000;    // 0.5 s noise only again
        constexpr int kTotal = kNoiseWarmup + kSpeechLen + kNoiseTail;

        std::vector<float> in(kTotal), out(kTotal);
        for (int i = 0; i < kTotal; ++i) {
            const float t = static_cast<float>(i) / 48000.0f;
            float x = kNoiseAmp * nextNoise();
            if (i >= kNoiseWarmup && i < kNoiseWarmup + kSpeechLen) {
                x += kSpeechAmp * (0.6f * std::sin(2.0f * kPi * 240.0f * t)
                                 + 0.3f * std::sin(2.0f * kPi * 720.0f * t)
                                 + 0.1f * std::sin(2.0f * kPi * 2100.0f * t));
            }
            in[static_cast<std::size_t>(i)] = x;
            float s = x;
            dn.ProcessFrame(&s, 1);
            out[static_cast<std::size_t>(i)] = s;
        }

        const float inNoiseDb = LinearToDb(ComputeRms(in, kNoiseWarmup + kSpeechLen + 4096));
        const float outNoiseDb = LinearToDb(ComputeRms(out, kNoiseWarmup + kSpeechLen + 4096));
        const float noiseDropDb = inNoiseDb - outNoiseDb;

        // Measure speech segment RMS (shifted by 512-sample latency).
        double inSpSum = 0.0, outSpSum = 0.0;
        for (int i = kNoiseWarmup + 4096; i < kNoiseWarmup + kSpeechLen - 1024; ++i) {
            const float xi = in[static_cast<std::size_t>(i)];
            const float xo = out[static_cast<std::size_t>(i + 512)];
            inSpSum += xi * xi;
            outSpSum += xo * xo;
        }
        const float speechLossDb = LinearToDb(static_cast<float>(std::sqrt(outSpSum)))
                                 - LinearToDb(static_cast<float>(std::sqrt(inSpSum)));
        std::printf("INFO: SpectralDenoiser noiseDrop=%.2f dB, speechDelta=%.2f dB, estFloor=%.1f dBFS\n",
                    noiseDropDb, speechLossDb, dn.NoiseFloorDbfs());
        std::fflush(stdout);

        Check(noiseDropDb >= 8.0f, "SpectralDenoiser should suppress stationary noise by >= 8 dB");
        Check(speechLossDb > -3.0f, "SpectralDenoiser must preserve speech energy within 3 dB");
    }

    // 3. Manual calibration countdown sanity.
    {
        SpectralDenoiser dn;
        dn.BeginCalibration(2048);
        Check(dn.IsCalibrating(), "BeginCalibration should mark calibrating active");
        float s = 0.01f;
        for (int i = 0; i < 3000; ++i) {
            dn.ProcessFrame(&s, 1);
        }
        Check(!dn.IsCalibrating(), "Calibration should finish after requested frames");
    }

    // 4. Mid-stream channel count switch (mono -> stereo -> mono) safety.
    {
        SpectralDenoiser dn;
        dn.Configure(48000.0, 0.75f, -16.0f);
        bool allFinite = true;
        for (int i = 0; i < 1024; ++i) {
            float mono = 0.2f * std::sin(2.0f * kPi * 300.0f * static_cast<float>(i) / 48000.0f);
            dn.ProcessFrame(&mono, 1);
            allFinite = allFinite && std::isfinite(mono) && std::abs(mono) <= 1.5f;
        }
        for (int i = 0; i < 1024; ++i) {
            float stereo[2] = { 0.2f, -0.2f };
            dn.ProcessFrame(stereo, 2);
            allFinite = allFinite && std::isfinite(stereo[0]) && std::isfinite(stereo[1]);
        }
        for (int i = 0; i < 1024; ++i) {
            float mono = 0.1f;
            dn.ProcessFrame(&mono, 1);
            allFinite = allFinite && std::isfinite(mono);
        }
        Check(allFinite, "SpectralDenoiser must cleanly reset across mid-stream channel switches");
    }

    // 5. Full Broadcast (FFT Denoise + Gate + De-Esser + AGC + Compressor + Lookahead) benchmark.
    {
        VoiceChain chain(48000.0);
        EnhancerParams bp = GetPresetParams(PresetId::Broadcast);
        std::vector<std::int16_t> buf(960);
        for (int i = 0; i < 960; ++i) {
            buf[static_cast<std::size_t>(i)] = static_cast<std::int16_t>(4500.0f * std::sin(2.0f * kPi * 300.0f * i / 48000.0f));
        }
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < 1000; ++i) {
            auto copy = buf;
            chain.ProcessPcm16(copy.data(), 960, 1, bp, static_cast<std::uint64_t>(i * 20));
        }
        const auto t1 = std::chrono::steady_clock::now();
        const double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
        std::printf("INFO: Full Broadcast chain (FFT Denoise ON, 20s audio) in %.2f ms (%.3f%% of 1 core)\n",
                    ms, (ms / 20000.0) * 100.0);
#if defined(_DEBUG) || !defined(NDEBUG)
        constexpr double kBroadcastBudgetMs = 15000.0;
#else
        constexpr double kBroadcastBudgetMs = 4000.0;
#endif
        Check(ms < kBroadcastBudgetMs, "Full Broadcast chain must stay well below real-time budget");
    }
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

    // 1. Hard disabled (enabled = false) must pass signal with 0 latency after fade-out.
    {
        VoiceChain disabledChain(48000.0);
        EnhancerParams dp = GetPresetParams(PresetId::Broadcast);
        dp.enabled = false;
        std::vector<std::int16_t> warmup(960, 1000);
        disabledChain.ProcessPcm16(warmup.data(), 960, 1, dp, 300); // 20 ms > 5 ms fade
        std::vector<std::int16_t> dryRef(960);
        for (int i = 0; i < 960; ++i) {
            dryRef[static_cast<std::size_t>(i)] = static_cast<std::int16_t>(8000.0f * std::sin(2.0f * kPi * 500.0f * i / 48000.0f));
        }
        auto testBuf = dryRef;
        disabledChain.ProcessPcm16(testBuf.data(), 960, 1, dp, 320);
        int maxDiff = 0;
        for (std::size_t i = 0; i < dryRef.size(); ++i) {
            maxDiff = std::max(maxDiff, std::abs(static_cast<int>(testBuf[i]) - static_cast<int>(dryRef[i])));
        }
        Check(maxDiff <= 1, "Hard-disabled VoiceChain must preserve input at 0 latency within 1 LSB");
    }

    // 2. Active A/B Bypass (enabled = true, bypass = true) must preserve input aligned to chain latency
    //    (512 FFT + 96 lookahead = 608 frames on Broadcast) so A/B toggling never comb-filters or jumps.
    {
        VoiceChain bypassChain(48000.0);
        EnhancerParams bp = GetPresetParams(PresetId::Broadcast);
        bp.bypass = true;

        constexpr int kTotalFrames = 960 * 3;
        std::vector<std::int16_t> dryAll(kTotalFrames);
        for (int i = 0; i < kTotalFrames; ++i) {
            dryAll[static_cast<std::size_t>(i)] =
                static_cast<std::int16_t>(8000.0f * std::sin(2.0f * kPi * 500.0f * static_cast<float>(i) / 48000.0f));
        }
        auto outAll = dryAll;
        for (int blk = 0; blk < 3; ++blk) {
            bypassChain.ProcessPcm16(outAll.data() + blk * 960, 960, 1, bp, static_cast<std::uint64_t>(300 + blk * 20));
        }
        const std::size_t lat = bypassChain.CurrentLatencyFrames();
        Check(lat == 632, "Broadcast preset dry-alignment latency should equal 512 (FFT) + 120 (2.5 ms lookahead)");

        int maxAlignedDiff = 0;
        for (std::size_t i = lat + 320; i < static_cast<std::size_t>(kTotalFrames); ++i) {
            maxAlignedDiff = std::max(
                maxAlignedDiff,
                std::abs(static_cast<int>(outAll[i]) - static_cast<int>(dryAll[i - lat])));
        }
        Check(maxAlignedDiff <= 1, "Latency-aligned A/B Bypass must preserve delayed dry samples within 1 LSB");

        // Toggle bypass live (true -> false -> true) and verify clean finite output.
        bp.bypass = false;
        bypassChain.ProcessPcm16(outAll.data(), 960, 1, bp, 400);
        bp.bypass = true;
        bypassChain.ProcessPcm16(outAll.data(), 960, 1, bp, 420);
        Check(bypassChain.GetMeters().outputRmsDb > -40.0f, "Live A/B bypass toggle must maintain continuous audio");
    }

    // 3. Idle meter decay helper sanity.
    {
        MeterSnapshot m;
        m.inputRmsDb = -18.0f;
        m.outputRmsDb = -19.0f;
        m.peakDb = -6.0f;
        m.gainReductionDb = -8.0f;
        m.noiseReductionDb = -12.0f;
        m.noiseFloorDb = -46.0f;
        m.lastCallbackTickMs = 1000;

        DecayMetersForIdle(m, 1080); // Within 120 ms hold window
        Check(std::abs(m.inputRmsDb - (-18.0f)) < 1.0e-4f, "Meters must hold within 120 ms window");

        DecayMetersForIdle(m, 3500); // > 2 seconds idle
        Check(m.inputRmsDb <= kMinDb + 1.0e-3f, "Idle inputRmsDb must decay to floor");
        Check(m.outputRmsDb <= kMinDb + 1.0e-3f, "Idle outputRmsDb must decay to floor");
        Check(m.gainReductionDb == 0.0f && m.noiseReductionDb == 0.0f, "Idle GR/NR meters must decay back to 0 dB");
        Check(std::abs(m.noiseFloorDb - (-46.0f)) < 1.0e-4f, "Learned noiseFloorDb must persist across idle decay");
    }

    // Zero / invalid arguments must safely no-op.
    std::vector<std::int16_t> dummy(128, 0);
    chain.ProcessPcm16(nullptr, 100, 1, params);
    chain.ProcessPcm16(dummy.data(), 0, 1, params);
    chain.ProcessPcm16(dummy.data(), 100, 0, params);
    chain.ProcessPcm16(dummy.data(), 100, 99, params);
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

#if defined(_DEBUG) || !defined(NDEBUG)
    constexpr double kPoolBudgetMs = 15000.0;
#else
    constexpr double kPoolBudgetMs = 2000.0;
#endif
    Check(processedCount == iterations, "StreamPool must hit bound slot 100% of frames under parameter writer contention");
    Check(elapsedMs < kPoolBudgetMs, "DSP benchmark must stay well below real-time budget");

    const MeterSnapshot m = pool.GetSlotMeters(slot);
    Check(m.processedFrames > 0, "MeterSnapshot processedFrames should advance");

    pool.UnbindSlot(1, 42);
    Check(!pool.IsSlotActive(slot), "UnbindSlot should deactivate slot");

    // Outgoing microphone path: disabled must return false and leave samples untouched.
    EnhancerParams outP = GetPresetParams(PresetId::Broadcast);
    outP.enabled = false;
    pool.SetOutgoingParams(outP);
    auto micBuf = frame;
    Check(!pool.ProcessOutgoingPcm16(micBuf.data(), 960, 1, 100), "Disabled outgoing mic must return edited=false");
    Check(micBuf == frame, "Disabled outgoing mic must not alter samples");

    outP.enabled = true;
    pool.SetOutgoingParams(outP);
    Check(pool.ProcessOutgoingPcm16(micBuf.data(), 960, 1, 120), "Enabled outgoing mic must return edited=true");
    Check(pool.GetOutgoingMeters().processedFrames == 960, "Outgoing mic meters should track processed frames");

    // Disabling outgoing mic after active audio must fade out cleanly (edited=true for fade block),
    // then return edited=false and leave samples untouched once WetMix reaches 0.
    outP.enabled = false;
    pool.SetOutgoingParams(outP);
    auto fadeBuf = frame;
    Check(pool.ProcessOutgoingPcm16(fadeBuf.data(), 960, 1, 140), "Outgoing fade-out block must still report edited=true");
    auto idleBuf = frame;
    Check(!pool.ProcessOutgoingPcm16(idleBuf.data(), 960, 1, 160), "Post-fade disabled outgoing mic must return edited=false");
    Check(idleBuf == frame, "Post-fade disabled outgoing mic must leave buffer untouched");

    pool.BeginOutgoingCalibration(48000);
    Check(pool.IsOutgoingCalibrating(), "Outgoing calibration should become active");
}

} // namespace

int main() {
    TestBiquadResponses();
    TestNoiseGate();
    TestAutoLeveler();
    TestSoftLimiter();
    TestStudioModules();
    TestSpectralDenoiser();
    TestVoiceChainSafetyAndModes();
    TestStreamPoolConcurrencyAndBenchmark();

    if (g_failures == 0) {
        std::printf("ALL DSP TESTS PASSED.\n");
        return EXIT_SUCCESS;
    }
    std::fprintf(stderr, "%d DSP TEST(S) FAILED.\n", g_failures);
    return EXIT_FAILURE;
}
