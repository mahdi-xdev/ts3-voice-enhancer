#include "cli/WavIo.h"
#include "dsp/DspPresets.h"
#include "dsp/VoiceChain.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

using namespace ts3ve;

namespace {

struct AudioMetrics {
    float rmsDb = dsp::kMinDb;
    float peakDb = dsp::kMinDb;
};

AudioMetrics MeasurePcm16(const std::vector<std::int16_t>& samples) {
    AudioMetrics m;
    if (samples.empty()) {
        return m;
    }
    double sum = 0.0;
    float peak = 0.0f;
    for (std::int16_t s : samples) {
        const float x = static_cast<float>(s) / 32768.0f;
        sum += static_cast<double>(x) * static_cast<double>(x);
        peak = std::max(peak, std::abs(x));
    }
    m.rmsDb = dsp::LinearToDb(static_cast<float>(std::sqrt(sum / static_cast<double>(samples.size()))));
    m.peakDb = dsp::LinearToDb(peak);
    return m;
}

wav::WavData BuildSelfTestFixture() {
    wav::WavData d;
    d.sampleRate = 48000;
    d.channels = 1;
    const int totalFrames = 48000 * 3; // 3 seconds: 1s noise + 1s voice+noise + 1s noise
    d.samples.resize(static_cast<std::size_t>(totalFrames));

    std::uint32_t rng = 0xC0FFEE11u;
    auto nextNoise = [&]() -> float {
        rng = rng * 1664525u + 1013904223u;
        return (static_cast<float>(rng >> 8) / static_cast<float>(1u << 24)) * 2.0f - 1.0f;
    };

    for (int i = 0; i < totalFrames; ++i) {
        const float t = static_cast<float>(i) / 48000.0f;
        float x = 0.04f * nextNoise();
        if (i >= 48000 && i < 96000) {
            x += 0.25f * (0.60f * std::sin(2.0f * dsp::kPi * 220.0f * t)
                        + 0.28f * std::sin(2.0f * dsp::kPi * 660.0f * t)
                        + 0.12f * std::sin(2.0f * dsp::kPi * 2800.0f * t));
        }
        const long q = std::lrintf(std::clamp(x, -1.0f, 1.0f) * 32767.0f);
        d.samples[static_cast<std::size_t>(i)] = static_cast<std::int16_t>(std::clamp(q, -32768L, 32767L));
    }
    return d;
}

void PrintUsage() {
    std::printf(
        "TS3 Voice Enhancer Offline CLI (strictly native C++17 DSP)\n"
        "Usage:\n"
        "  ts3ve_cli --in <input.wav> --out <output.wav> [options]\n"
        "  ts3ve_cli --self-test [--out <output.wav>] [options]\n\n"
        "Options:\n"
        "  --preset <name>    natural | clarity | anti_boom | whisper_boost | studio | broadcast\n"
        "  --denoise <0..1>   Override FFT spectral noise suppression strength\n"
        "  --no-denoise       Disable FFT spectral noise suppression\n"
        "  --help             Show this help message\n"
    );
}

} // namespace

int main(int argc, char** argv) {
    std::string inPath;
    std::string outPath;
    dsp::PresetId preset = dsp::PresetId::Broadcast;
    bool selfTest = false;
    bool overrideDenoise = false;
    bool denoiseOn = true;
    float denoiseStrength = 0.75f;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--help" || arg == "-h") {
            PrintUsage();
            return EXIT_SUCCESS;
        } else if (arg == "--self-test") {
            selfTest = true;
        } else if (arg == "--in" && i + 1 < argc) {
            inPath = argv[++i];
        } else if (arg == "--out" && i + 1 < argc) {
            outPath = argv[++i];
        } else if (arg == "--preset" && i + 1 < argc) {
            const std::string_view key(argv[++i]);
            preset = dsp::PresetFromKey(key);
            if (key != dsp::PresetToKey(preset)) {
                std::fprintf(stderr, "Unknown preset '%.*s'.\n", static_cast<int>(key.size()), key.data());
                PrintUsage();
                return EXIT_FAILURE;
            }
        } else if (arg == "--denoise" && i + 1 < argc) {
            const std::string_view valStr(argv[++i]);
            float parsedVal = 0.0f;
            const auto res = std::from_chars(valStr.data(), valStr.data() + valStr.size(), parsedVal);
            if (res.ec != std::errc{} || res.ptr != valStr.data() + valStr.size()
                || !std::isfinite(parsedVal) || parsedVal < 0.0f || parsedVal > 1.0f) {
                std::fprintf(stderr, "Invalid --denoise number '%.*s' (expected 0.0 to 1.0).\n",
                             static_cast<int>(valStr.size()), valStr.data());
                return EXIT_FAILURE;
            }
            overrideDenoise = true;
            denoiseOn = true;
            denoiseStrength = parsedVal;
        } else if (arg == "--no-denoise") {
            overrideDenoise = true;
            denoiseOn = false;
        } else {
            std::fprintf(stderr, "Unknown or incomplete option: %s\n", argv[i]);
            PrintUsage();
            return EXIT_FAILURE;
        }
    }

    wav::WavData audio;
    if (selfTest) {
        audio = BuildSelfTestFixture();
    } else {
        if (inPath.empty() || outPath.empty()) {
            PrintUsage();
            return EXIT_FAILURE;
        }
        std::string err;
        if (!wav::ReadWavPcm16(inPath, audio, &err)) {
            std::fprintf(stderr, "Error reading WAV: %s\n", err.c_str());
            return EXIT_FAILURE;
        }
    }

    dsp::EnhancerParams params = dsp::GetPresetParams(preset);
    if (overrideDenoise) {
        params.denoiseEnabled = denoiseOn;
        params.denoiseStrength = denoiseStrength;
    }

    const AudioMetrics before = MeasurePcm16(audio.samples);
    wav::WavData processed = audio;

    const int totalFrames = static_cast<int>(processed.samples.size() / processed.channels);
    dsp::VoiceChain chain(static_cast<double>(processed.sampleRate));

    constexpr int kChunkFrames = 960; // 20 ms chunks matching TeamSpeak callbacks
    const auto t0 = std::chrono::steady_clock::now();
    int offset = 0;
    while (offset < totalFrames) {
        const int frames = std::min(kChunkFrames, totalFrames - offset);
        chain.ProcessPcm16(
            processed.samples.data() + static_cast<std::size_t>(offset) * processed.channels,
            frames,
            processed.channels,
            params,
            0);
        offset += frames;
    }
    const auto t1 = std::chrono::steady_clock::now();

    const AudioMetrics after = MeasurePcm16(processed.samples);
    const double elapsedMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
    const double audioMs = (static_cast<double>(totalFrames) / static_cast<double>(processed.sampleRate)) * 1000.0;
    const double cpuPct = (audioMs > 0.0) ? (elapsedMs / audioMs) * 100.0 : 0.0;
    const double rtf = (elapsedMs > 0.0) ? (audioMs / elapsedMs) : 0.0;
    const auto meters = chain.GetMeters();

    std::printf("=== TS3 Voice Enhancer CLI Report ===\n");
    std::printf("Preset       : %s (denoise=%s, strength=%.2f)\n",
                dsp::PresetDisplayName(params.preset),
                params.denoiseEnabled ? "ON" : "OFF",
                params.denoiseStrength);
    std::printf("Format       : %u Hz, %u ch, %.2f s\n",
                processed.sampleRate, processed.channels, audioMs / 1000.0);
    std::printf("Input        : RMS %.2f dBFS | Peak %.2f dBFS\n", before.rmsDb, before.peakDb);
    std::printf("Output       : RMS %.2f dBFS | Peak %.2f dBFS\n", after.rmsDb, after.peakDb);
    std::printf("Noise Floor  : %.2f dBFS | Limiter Ceil: %.2f dBFS\n", meters.noiseFloorDb, params.limiterCeilingDbfs);
    std::printf("Performance  : %.2f ms (%.1fx real-time, %.3f%% of 1 core)\n", elapsedMs, rtf, cpuPct);

    if (!outPath.empty()) {
        std::string err;
        if (!wav::WriteWavPcm16(outPath, processed, &err)) {
            std::fprintf(stderr, "Error writing WAV: %s\n", err.c_str());
            return EXIT_FAILURE;
        }
        std::printf("Saved        : %s\n", outPath.c_str());
    }

    if (selfTest) {
        if (after.peakDb > params.limiterCeilingDbfs + 0.15f) {
            std::fprintf(stderr, "SELF-TEST FAIL: Output peak exceeded limiter ceiling.\n");
            return EXIT_FAILURE;
        }
        // Check tail noise reduction on the final 0.5 s (samples 120000..144000).
        std::vector<std::int16_t> inTail(audio.samples.begin() + 120000, audio.samples.end());
        std::vector<std::int16_t> outTail(processed.samples.begin() + 120000, processed.samples.end());
        const float noiseDropDb = MeasurePcm16(inTail).rmsDb - MeasurePcm16(outTail).rmsDb;
        std::printf("Self-Test    : Tail Noise Drop = %.2f dB\n", noiseDropDb);
        if (params.denoiseEnabled && noiseDropDb < 10.0f) {
            std::fprintf(stderr, "SELF-TEST FAIL: Expected >= 10 dB tail noise reduction.\n");
            return EXIT_FAILURE;
        }
        std::printf("SELF-TEST PASSED.\n");
    }

    return EXIT_SUCCESS;
}
