# Architecture

TS3 Voice Enhancer follows a strict three-layer separation designed for **real-time audio safety**, **standalone testability**, and **zero runtime dependencies**.

```text
+--------------------------------------------------------------+
|  ts3_voice_enhancer.dll (TS3 API 26 + Native Win32 UI)       |
|  - PluginExports.cpp       (C ABI boundary, noexcept audio)  |
|  - PluginLifecycle.cpp     (Lock-free audio drain shutdown)  |
|  - TeamSpeakApiAdapter     (Safe wrapper + freeMemory RAII)  |
|  - ClientRegistry          (Control-thread UID <-> slot map) |
|  - UiThread / SettingsWin  (Dedicated Win32 message thread)  |
+-----------------------------+--------------------------------+
                              |
+-----------------------------v--------------------------------+
|  ts3ve_core (Static Library)                                 |
|  - MiniJson                (Zero-dep RFC 8259 JSON parser)   |
|  - Settings / SettingsStore(Atomic write + corrupt recovery) |
|  - Utf8 / Logger / Win32Helpers                              |
+-----------------------------+--------------------------------+
                              |
+-----------------------------v--------------------------------+
|  ts3ve_dsp (Pure C++17 Static Library, zero Win32 / TS3)     |
|  - BiquadFilter            (RBJ DF2T HPF / DeMud / EQ / LPF) |
|  - NoiseGate               (Hysteresis downward expander)    |
|  - AutoLeveler             (Speech-aware RMS AGC)            |
|  - SoftLimiter             (C1 soft-knee tanh ceiling guard) |
|  - VoiceChain              (Shared per-stream pipeline)      |
|  - StreamPool              (64 fixed slots + SeqLock params) |
+--------------------------------------------------------------+
```

## Threading & Lock-Free Audio Model

| Thread | Responsibilities | Blocking / Allocation |
| :--- | :--- | :--- |
| **TeamSpeak Audio Thread** (`onEditPlaybackVoiceDataEvent`) | Scans 64 pre-allocated `StreamPool` slots, reads `EnhancerParams` via wait-free `paramSeq` SeqLock (falling back to cached params on writer collision), runs `VoiceChain::ProcessPcm16`, updates relaxed atomic meters. | **Zero** heap alloc, **zero** mutex, **zero** I/O, **zero** TS3 SDK calls |
| **TeamSpeak Control / Qt Thread** | Handles join/leave/rename/tab events, queries `CLIENT_UNIQUE_IDENTIFIER` via SDK, binds slots, posts non-blocking refresh messages to `UiThread`. | Control mutex only (never contends with audio) |
| **Dedicated Win32 UI Thread** (`UiThread`) | Owns the Settings window, handles slider/preset events, polls `MeterSnapshot` atomics at 20 Hz via `WM_TIMER`, persists `settings.json` atomically. | Never blocks TeamSpeak's Qt UI thread |

## Race-Free Shutdown

`PluginLifecycle::Shutdown()` clears `std::atomic<StreamPool*> g_audioPool` with `release` semantics, then waits until `g_audioInFlight` reaches `0` before tearing down UI, saving settings, and destroying `PluginContext`. This guarantees zero use-after-free without putting any mutex on the audio callback.

## Reusing the DSP Core for v1.1 (Outgoing Mic)

`StreamPool` already reserves a dedicated `VoiceChain` (`OutgoingChain()`). v1.1 will wire `ts3plugin_onEditCapturedVoiceDataEvent` through the exact same `ts3ve_dsp` pipeline with a warning to avoid double-stacking TeamSpeak's built-in capture AGC/NR.
