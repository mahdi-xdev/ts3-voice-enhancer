# Studio DSP Design

TeamSpeak 3 audio callbacks deliver **48 kHz, signed 16-bit PCM (`short*`)**. Every incoming and outgoing frame passes through the exact same pure C++17 `VoiceChain` using `/fp:precise` so `std::isfinite()` NaN/Inf sanitization is never optimized away.

## Studio Console Signal Flow

```text
PCM16 (48 kHz, 1..8 ch)
  -> float [-1, 1] + NaN/Inf/denormal sanitization
  -> Input Trim Gain (-12..+12 dB)
  -> Biquad High-Pass Filter (40..180 Hz, Q=0.707)       [kills rumble & plosives]
  -> Pure C++17 FFT Spectral Noise Suppressor (512-pt)   [suppresses steady fan/hiss/hum]
  -> Hysteresis Downward Expander / Noise Gate (120 ms)  [cleans silence tails smoothly]
  -> Warmth Low-Shelf (130 Hz)                           [adds broadcast body]
  -> De-Mud Peaking Cut (280 Hz)                         [clears boxiness]
  -> Clarity Peaking Boost (3.2 kHz)                     [lifts vocal intelligibility]
  -> Soft Low-Pass Filter (4..18 kHz)                    [tames harsh ultrasonic hiss]
  -> Split-Band De-Esser (6.2 kHz bandpass subtraction)  [softens "s/sh/z" harshness]
  -> Speech-Aware RMS Auto-Leveler (AGC)                 [balances whispers & loud voices]
  -> Soft-Knee Vocal Compressor (6 dB knee)              [smooths intra-word dynamics]
  -> O(1) Lookahead Peak Limiter + C1 tanh Ceiling Guard [zero-clipping peak safety]
  -> 5 ms Click-Free Dry/Wet A/B Bypass Crossfade
  -> PCM16 output
```

> **Why Denoise → Gate → EQ?** Removing steady room noise and gating *before* boosting `Warmth` / `Clarity` prevents elevated high-frequency hiss from falsely opening the gate or distorting the noise estimate.

## Key Engineering Highlights

### 1. Pure C++17 512-pt Radix-2 FFT Spectral Noise Suppressor
- **Windowing:** Periodic `sqrt-Hann` (`w[n]^2 + w[n + N/2]^2 == 1`) with 50% overlap-add (`10.67 ms` total latency when enabled; `0 ms` when disabled). Verified unity COLA reconstruction error `< 1e-4`.
- **Cold-Start Safety:** Auto-seeds only from quiet frames (`< -24 dBFS`) so reloading while someone speaks never learns their voice as noise.
- **Noise Tracking:** Uses balanced symmetric updates during low-activity frames (`highSnrRatio < 0.18 && meanGamma < 2.1`) to avoid minimum-statistics downward bias, freezing during active speech.
- **Decision-Directed Wiener Gain:** Smooths a-priori SNR (`alpha = 0.96`) with 3-bin frequency smoothing and asymmetric temporal smoothing to minimize musical noise.
- **Measured Performance (`DspTests`):** Stationary broadband noise floor accurately tracked to `-30.7 dBFS` (actual `-30.8 dBFS`), **`17.99 dB` noise suppression**, **`-1.67 dB` speech delta** (**`+16.3 dB` SNR gain**).

### 2. Built-In Presets

| Preset | HPF | Denoise | Warmth | De-Mud | Clarity | LPF | Gate Thr/Depth | De-Esser | Target RMS | Comp Thr / Ratio | Limiter |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| **Natural** | 75 Hz | Off | 0.0 dB | -1.0 dB | +1.5 dB | 14 kHz | -50 / -14 dB | Off | -20 dBFS | Off | -1.0 dBFS |
| **Clarity** | 95 Hz | 65% | 0.0 dB | -3.0 dB | +4.0 dB | 12.5 kHz | -46 / -18 dB | On | -19 dBFS | -21 / 2.8:1 | -1.0 dBFS |
| **Anti-Boom** | 130 Hz | 60% | -2.0 dB | -5.0 dB | +1.5 dB | 11.5 kHz | -46 / -18 dB | Off | -20 dBFS | -22 / 2.5:1 | -1.0 dBFS |
| **Whisper Boost** | 85 Hz | 72% | +0.5 dB | -1.5 dB | +3.0 dB | 12 kHz | -54 / -12 dB | On | -17 dBFS | -24 / 3.5:1 | -0.8 dBFS |
| **Studio** | 80 Hz | 70% | +1.5 dB | -2.2 dB | +2.5 dB | 16 kHz | -48 / -16 dB | On | -18 dBFS | -20 / 3.2:1 | -0.8 dBFS |
| **Broadcast** | 85 Hz | 75% | +2.2 dB | -2.8 dB | +3.0 dB | 15.5 kHz | -45 / -20 dB | On | -17.5 dBFS | -19 / 3.8:1 | -1.0 dBFS |

## Honest Physics & Limitations

Classical real-time DSP handles **steady noise** (fans, AC, hum, mic hiss), loudness imbalance, harsh sibilance, boominess, muffled tone, and peak clipping extremely well. Non-stationary impulse noises (mechanical keyboard clacks, barking, dishes) and severely distorted source hardware microphones or very low Opus bitrates cannot be fully reconstructed without source-side fixes or optional neural denoisers.
