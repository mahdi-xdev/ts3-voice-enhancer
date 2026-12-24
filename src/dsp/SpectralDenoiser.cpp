#include "dsp/SpectralDenoiser.h"

#include <algorithm>
#include <cmath>

namespace ts3ve::dsp {

namespace {
constexpr float kEpsPsd = 1.0e-10f;
constexpr int kAutoInitFrames = 8; // ~43 ms initial ambient estimate on cold start
} // namespace

SpectralDenoiser::FftTables::FftTables() noexcept {
    // Periodic sqrt-Hann window satisfies strict 50% overlap COLA: w[n]^2 + w[n+N/2]^2 == 1.
    for (std::size_t n = 0; n < kFftSize; ++n) {
        const double hann = 0.5 * (1.0 - std::cos((2.0 * static_cast<double>(kPi) * static_cast<double>(n))
                                                  / static_cast<double>(kFftSize)));
        window[n] = static_cast<float>(std::sqrt(std::max(0.0, hann)));
    }

    // Bit-reversal table for 512 = 2^9.
    constexpr std::size_t kLogN = 9;
    for (std::size_t i = 0; i < kFftSize; ++i) {
        std::size_t x = i;
        std::size_t rev = 0;
        for (std::size_t b = 0; b < kLogN; ++b) {
            rev = (rev << 1) | (x & 1u);
            x >>= 1;
        }
        bitRev[i] = rev;
    }

    // Precomputed twiddles for forward FFT.
    for (std::size_t k = 0; k < kFftSize / 2; ++k) {
        const double angle = -2.0 * static_cast<double>(kPi) * static_cast<double>(k) / static_cast<double>(kFftSize);
        twiddles[k] = { static_cast<float>(std::cos(angle)), static_cast<float>(std::sin(angle)) };
    }
}

const SpectralDenoiser::FftTables& SpectralDenoiser::Tables() noexcept {
    static const FftTables kTables;
    return kTables;
}

SpectralDenoiser::SpectralDenoiser() noexcept {
    (void)Tables();
    Reset();
}

void SpectralDenoiser::Configure(double sampleRate, float strength, float maxCutDb) noexcept {
    sampleRate_ = (sampleRate > 0.0) ? sampleRate : static_cast<double>(kDefaultSampleRate);
    strength_ = ClampFinite(strength, 0.0f, 1.0f, 0.65f);
    const float cutDb = ClampFinite(maxCutDb, -28.0f, -4.0f, -16.0f);
    gainFloor_ = DbToLinear(cutDb);
}

void SpectralDenoiser::Reset() noexcept {
    hopPos_ = 0;
    noiseInitialized_ = false;
    initFramesSeen_ = 0;
    lastChannels_ = 0;
    lastReductionDb_ = 0.0f;
    lastNoiseFloorDb_ = kMinDb;
    calibSamplesRemaining_.store(0, std::memory_order_relaxed);

    for (auto& c : ch_) {
        c.inputRing.fill(0.0f);
        c.olaBuf.fill(0.0f);
        c.fftBuf.fill({});
    }
    noisePsd_.fill(kEpsPsd);
    prevPower_.fill(0.0f);
    prevGain_.fill(1.0f);
    curGain_.fill(1.0f);
}

void SpectralDenoiser::BeginCalibration(int frameCount) noexcept {
    if (frameCount <= 0) {
        calibSamplesRemaining_.store(0, std::memory_order_relaxed);
        return;
    }
    calibSamplesRemaining_.store(frameCount, std::memory_order_relaxed);
}

void SpectralDenoiser::ComputeFft(std::array<Complex, kFftSize>& buf, bool inverse) const noexcept {
    const auto& tables = Tables();
    for (std::size_t i = 0; i < kFftSize; ++i) {
        const std::size_t j = tables.bitRev[i];
        if (i < j) {
            std::swap(buf[i], buf[j]);
        }
    }

    for (std::size_t len = 2; len <= kFftSize; len <<= 1) {
        const std::size_t half = len >> 1;
        const std::size_t step = kFftSize / len;
        for (std::size_t start = 0; start < kFftSize; start += len) {
            for (std::size_t k = 0; k < half; ++k) {
                const Complex twBase = tables.twiddles[k * step];
                const Complex w{ twBase.re, inverse ? -twBase.im : twBase.im };

                const Complex u = buf[start + k];
                const Complex vRaw = buf[start + k + half];
                const Complex v{
                    w.re * vRaw.re - w.im * vRaw.im,
                    w.re * vRaw.im + w.im * vRaw.re
                };

                buf[start + k] = { u.re + v.re, u.im + v.im };
                buf[start + k + half] = { u.re - v.re, u.im - v.im };
            }
        }
    }

    if (inverse) {
        constexpr float kInvN = 1.0f / static_cast<float>(kFftSize);
        for (auto& s : buf) {
            s.re = SanitizeSample(s.re * kInvN);
            s.im = SanitizeSample(s.im * kInvN);
        }
    }
}

void SpectralDenoiser::ProcessHop(int activeChannels) noexcept {
    const auto& tables = Tables();

    // Forward FFT on each active channel and compute frame time-domain RMS.
    float framePowerSum = 0.0f;
    for (int c = 0; c < activeChannels; ++c) {
        auto& state = ch_[static_cast<std::size_t>(c)];
        for (std::size_t n = 0; n < kFftSize; ++n) {
            const float raw = SanitizeSample(state.inputRing[n]);
            framePowerSum += raw * raw;
            state.fftBuf[n] = { raw * tables.window[n], 0.0f };
        }
        ComputeFft(state.fftBuf, false);
    }
    const float frameRmsDb = LinearToDb(std::sqrt(framePowerSum / static_cast<float>(kFftSize * activeChannels)));

    if (unityTestMode_ || strength_ <= 1.0e-3f) {
        curGain_.fill(1.0f);
        lastReductionDb_ = 0.0f;
    } else {
        // Compute linked mean power spectrum across active channels.
        std::array<float, kNumBins> power{};
        float meanGamma = 0.0f;
        const float invCh = 1.0f / static_cast<float>(activeChannels);

        // Parseval scale for periodic sqrt-Hann window: sum(w^2) = N / 2.
        constexpr float kPsdToPower = 1.0f / (static_cast<float>(kFftSize) * 0.5f);
        float avgNoisePsd = 0.0f;
        int highSnrBins = 0;

        for (std::size_t k = 0; k < kNumBins; ++k) {
            float p = 0.0f;
            for (int c = 0; c < activeChannels; ++c) {
                const Complex bin = ch_[static_cast<std::size_t>(c)].fftBuf[k];
                p += (bin.re * bin.re + bin.im * bin.im);
            }
            p = SanitizeSample(p * invCh);
            power[k] = p;
            if (noiseInitialized_) {
                const float g = p / std::max(noisePsd_[k], kEpsPsd);
                meanGamma += g;
                if (g > 3.2f) {
                    ++highSnrBins;
                }
            }
        }
        meanGamma /= static_cast<float>(kNumBins);
        const float highSnrRatio = static_cast<float>(highSnrBins) / static_cast<float>(kNumBins);

        // Check manual calibration countdown.
        const int rem = calibSamplesRemaining_.load(std::memory_order_relaxed);
        const bool manualCalib = (rem > 0);
        if (manualCalib) {
            const int nextRem = std::max(0, rem - static_cast<int>(kHopSize));
            calibSamplesRemaining_.store(nextRem, std::memory_order_relaxed);
        }

        // Update noise floor estimate.
        // During cold start, only auto-seed from quiet frames (< -24 dBFS) so reloading
        // while someone is speaking never treats their voice as background noise.
        if (!noiseInitialized_) {
            if (manualCalib || frameRmsDb < -24.0f) {
                ++initFramesSeen_;
                const float a = (initFramesSeen_ == 1) ? 0.0f : 0.72f;
                for (std::size_t k = 0; k < kNumBins; ++k) {
                    noisePsd_[k] = std::max(kEpsPsd, a * noisePsd_[k] + (1.0f - a) * power[k]);
                }
                if (initFramesSeen_ >= kAutoInitFrames) {
                    noiseInitialized_ = true;
                }
            }
        } else if (manualCalib) {
            for (std::size_t k = 0; k < kNumBins; ++k) {
                noisePsd_[k] = std::max(kEpsPsd, 0.85f * noisePsd_[k] + 0.15f * power[k]);
            }
        } else {
            // For exponential noise PSD, P(power > 3.2 * mean) ~= exp(-3.2) ~= 4.1%.
            // Using balanced symmetric updates during low-activity frames prevents
            // minimum-statistics downward bias while freezing during active speech.
            const bool likelyNoiseOnly = (highSnrRatio < 0.18f && meanGamma < 2.1f);
            for (std::size_t k = 0; k < kNumBins; ++k) {
                const float pk = power[k];
                const float nk = noisePsd_[k];
                if (likelyNoiseOnly) {
                    noisePsd_[k] = std::max(kEpsPsd, 0.94f * nk + 0.06f * pk);
                } else if (pk < nk * 0.85f) {
                    // Very gentle downward relaxation if ambient noise actually dropped.
                    noisePsd_[k] = std::max(kEpsPsd, 0.992f * nk + 0.008f * pk);
                }
            }
        }

        // Decision-directed Wiener gain estimator (reduces musical noise strongly).
        if (!noiseInitialized_ && !manualCalib) {
            curGain_.fill(1.0f);
            lastReductionDb_ = 0.0f;
            lastNoiseFloorDb_ = kMinDb;
        } else {
            constexpr float kAlphaDd = 0.96f;
            const float overSub = 0.80f + 2.20f * strength_;
            std::array<float, kNumBins> rawGain{};

            for (std::size_t k = 0; k < kNumBins; ++k) {
                const float noise = std::max(noisePsd_[k], kEpsPsd);
                avgNoisePsd += noise;

                const float gamma = std::clamp(power[k] / noise, 0.0f, 1000.0f);
                const float prevSpeech = (prevGain_[k] * prevGain_[k]) * prevPower_[k];
                const float xi = std::max(0.0f, kAlphaDd * (prevSpeech / noise) + (1.0f - kAlphaDd) * std::max(gamma - 1.0f, 0.0f));

                const float xiScaled = xi / overSub;
                float g = xiScaled / (xiScaled + 1.0f);
                g = std::clamp(g, gainFloor_, 1.0f);
                rawGain[k] = g;
            }

            avgNoisePsd /= static_cast<float>(kNumBins);
            lastNoiseFloorDb_ = LinearToDb(std::sqrt(std::max(0.0f, avgNoisePsd * kPsdToPower)));

            // Frequency smoothing suppresses isolated tonal chirps.
            float avgGain = 0.0f;
            for (std::size_t k = 0; k < kNumBins; ++k) {
                const float gLeft = (k > 0) ? rawGain[k - 1] : rawGain[k];
                const float gRight = (k + 1 < kNumBins) ? rawGain[k + 1] : rawGain[k];
                const float gFreq = 0.20f * gLeft + 0.60f * rawGain[k] + 0.20f * gRight;

                // Asymmetric temporal smoothing: fast open on consonants, smooth close on tails.
                const float prev = curGain_[k];
                const float tCoeff = (gFreq > prev) ? 0.30f : 0.76f;
                const float gSmooth = std::clamp(tCoeff * prev + (1.0f - tCoeff) * gFreq, gainFloor_, 1.0f);

                curGain_[k] = gSmooth;
                prevGain_[k] = gSmooth;
                prevPower_[k] = power[k];
                avgGain += gSmooth;
            }
            avgGain /= static_cast<float>(kNumBins);
            lastReductionDb_ = std::min(0.0f, LinearToDb(avgGain));
        }
    }

    // Apply Hermitian-symmetric gain mask, inverse FFT, and overlap-add.
    for (int c = 0; c < activeChannels; ++c) {
        auto& state = ch_[static_cast<std::size_t>(c)];
        state.fftBuf[0].re *= curGain_[0];
        state.fftBuf[0].im *= curGain_[0];
        state.fftBuf[kFftSize / 2].re *= curGain_[kFftSize / 2];
        state.fftBuf[kFftSize / 2].im *= curGain_[kFftSize / 2];

        for (std::size_t k = 1; k < kFftSize / 2; ++k) {
            const float g = curGain_[k];
            state.fftBuf[k].re *= g;
            state.fftBuf[k].im *= g;
            state.fftBuf[kFftSize - k].re *= g;
            state.fftBuf[kFftSize - k].im *= g;
        }

        ComputeFft(state.fftBuf, true);

        // Shift overlap-add buffer left by hop size and add newly synthesized frame.
        for (std::size_t n = 0; n < kHopSize; ++n) {
            state.olaBuf[n] = state.olaBuf[n + kHopSize];
            state.olaBuf[n + kHopSize] = 0.0f;
        }
        for (std::size_t n = 0; n < kFftSize; ++n) {
            state.olaBuf[n] = SanitizeSample(state.olaBuf[n] + state.fftBuf[n].re * tables.window[n]);
        }

        // Slide input analysis window left by hop size.
        for (std::size_t n = 0; n < kHopSize; ++n) {
            state.inputRing[n] = state.inputRing[n + kHopSize];
        }
    }
}

void SpectralDenoiser::ProcessFrame(float* frame, int channels) noexcept {
    if (!frame || channels <= 0 || channels > static_cast<int>(kMaxStftChannels)) {
        return;
    }
    if (lastChannels_ != 0 && lastChannels_ != channels) {
        const int savedCalib = calibSamplesRemaining_.load(std::memory_order_relaxed);
        Reset();
        calibSamplesRemaining_.store(savedCalib, std::memory_order_relaxed);
    }
    lastChannels_ = channels;

    for (int c = 0; c < channels; ++c) {
        auto& state = ch_[static_cast<std::size_t>(c)];
        state.inputRing[kHopSize + hopPos_] = SanitizeSample(frame[c]);
        frame[c] = SanitizeSample(state.olaBuf[hopPos_]);
    }

    ++hopPos_;
    if (hopPos_ >= kHopSize) {
        hopPos_ = 0;
        ProcessHop(channels);
    }
}

} // namespace ts3ve::dsp
