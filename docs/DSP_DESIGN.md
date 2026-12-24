# DSP Design

All TeamSpeak 3 voice callbacks deliver **48 kHz, signed 16-bit PCM (`short*`)**. Every incoming frame is converted to normalized `float` (`[-1.0, 1.0]`), processed through the shared `VoiceChain`, and safely rounded back to `int16_t` with clamping.

## Signal Flow

```text
PCM16 (48 kHz, 1..8 ch)
  -> float [-1, 1] + NaN/Inf/denormal sanitization
  -> Input Trim Gain (-12..+12 dB)
  -> Biquad High-Pass Filter (40..180 Hz, Q=0.707)
  -> Biquad De-Mud Peaking EQ (280 Hz, Q=1.1, -8..+4 dB)
  -> Biquad Clarity Peaking EQ (3.2 kHz, Q=0.9, -4..+8 dB)
  -> Biquad Low-Pass Filter (4..18 kHz, Q=0.707)
  -> Hysteresis Downward Expander / Noise Gate (hold 120 ms)
  -> Speech-Aware RMS Auto-Leveler (AGC)
  -> Smooth Peak Limiter + C1 Soft-Knee Ceiling Guard
  -> 5 ms Click-Free Dry/Wet A/B Bypass Crossfade
  -> PCM16 output
```

## Key Design Decisions

### 1. Separated Identity vs. Parameter SeqLocks
`StreamPool::StreamSlot` keeps two independent SeqLocks:
- `bindingSeq`: changes only when a client joins/leaves a channel.
- `paramSeq`: changes whenever a user drags a slider or switches presets.

If a slider update collides with an audio callback, the audio thread immediately processes the frame with `cachedParams` instead of dropping the frame. Verified in `DspTests`: **1000/1000 processed frames** under continuous writer contention.

### 2. Speech-Aware Auto-Leveler
The AGC tracks short-term RMS power (`55 ms`) and compares against an activity floor derived from the gate threshold. During silence or low room hiss, gain gently decays back toward `0 dB` instead of boosting background noise. Asymmetric ballistics duck loud bursts quickly (`65 ms`) and lift quiet voices smoothly (`320 ms`).

### 3. C1 Soft-Knee Ceiling Guard
Below `80%` of the limiter ceiling, `SoftLimiter::SoftClip` is completely linear (`y = x`). Above the knee `k = 0.8 * c`, `y = k + (c - k) * tanh((|x| - k) / (c - k))` guarantees smooth limiting strictly below `ceiling` for any finite input spike.

### 4. Numerical Safety (`/fp:precise`)
The build intentionally uses `/fp:precise` rather than `/fp:fast` so `std::isfinite()` checks cannot be optimized away, ensuring corrupt decoder samples or subnormals cannot poison biquad feedback registers.

## Built-In Presets

| Preset | HPF | De-Mud (280 Hz) | Clarity (3.2 kHz) | LPF | Gate Thresh / Depth | Target RMS | Max Boost | Limiter |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| **Natural** | 75 Hz | -1.0 dB | +1.5 dB | 14 kHz | -50 dBFS / -14 dB | -20 dBFS | +8 dB | -1.0 dBFS |
| **Clarity** | 95 Hz | -3.0 dB | +4.0 dB | 12 kHz | -45 dBFS / -20 dB | -19 dBFS | +10 dB | -1.0 dBFS |
| **Anti-Boom** | 130 Hz | -5.0 dB | +1.0 dB | 11 kHz | -46 dBFS / -18 dB | -20 dBFS | +8 dB | -1.0 dBFS |
| **Whisper Boost** | 85 Hz | -1.5 dB | +3.0 dB | 12 kHz | -54 dBFS / -12 dB | -17 dBFS | +16 dB | -0.8 dBFS |
| **Studio** | 80 Hz | -2.0 dB | +2.5 dB | 16 kHz | -48 dBFS / -16 dB | -18 dBFS | +12 dB | -0.6 dBFS |

## Honest Limitations

Real-time classical DSP cannot reconstruct missing harmonics from severely clipped hardware microphones, very low Opus channel bitrates, or heavy packet loss.
