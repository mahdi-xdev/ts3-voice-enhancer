# Architecture

TS3 Voice Enhancer (`v1.1.0`) uses a strictly native three-layer separation designed for **real-time audio safety**, **standalone testability**, and **zero runtime dependencies**.

```text
+-------------------------------------------------------------------+
|  ts3_voice_enhancer.dll (TS3 API 26 + Native Win32 Studio UI)     |
|  - PluginExports.cpp       (C ABI, incoming + outgoing hooks)     |
|  - PluginLifecycle.cpp     (Lock-free g_audioInFlight shutdown)   |
|  - TeamSpeakApiAdapter     (Safe SDK wrapper + freeMemory)        |
|  - ClientRegistry          (Control-thread UID <-> slot + mic)    |
|  - UiThread / SettingsWin  (Dual-mode Win32 studio console)       |
+------------------------------+------------------------------------+
                               |
+------------------------------v------------------------------------+
|  ts3ve_core (Static Library)                                      |
|  - MiniJson                (Zero-dep RFC 8259 JSON parser/writer) |
|  - Settings / SettingsStore(Schema v2, reads v1, atomic + backup) |
|  - Utf8 / Logger / Win32Helpers                                   |
+------------------------------+------------------------------------+
                               |
+------------------------------v------------------------------------+
|  ts3ve_dsp (Pure C++17 Static Library, zero Win32 / TS3)          |
|  - BiquadFilter            (RBJ DF2T HPF/LPF/LowShelf/BPF/Peak)   |
|  - SpectralDenoiser        (512-pt Radix-2 FFT + DD-Wiener OLA)   |
|  - NoiseGate               (Hysteresis downward expander)         |
|  - DeEsser                 (Split-band 6.2 kHz sibilance control) |
|  - AutoLeveler             (Speech-aware RMS AGC)                 |
|  - VoiceCompressor         (Soft-knee vocal compressor)           |
|  - SoftLimiter             (O(1) 2 ms lookahead + C1 tanh guard)  |
|  - VoiceChain              (Shared incoming & outgoing pipeline)  |
|  - StreamPool              (64 heap-prealloc slots + outgoing)    |
+------------------------------+------------------------------------+
                               ^
                               |
+------------------------------+------------------------------------+
|  ts3ve_cli.exe (Offline Native WAV Processor & Benchmark Tool)    |
|  - WavIo                   (Native RIFF/WAVE PCM16 reader/writer) |
|  - Main                    (Preset CLI, self-test, SNR/CPU stats) |
+-------------------------------------------------------------------+
```

## Threading & Lock-Free Audio Model

| Thread | Responsibilities | Allocation / Locks |
| :--- | :--- | :--- |
| **TS3 Playback Audio Thread** (`onEditPlaybackVoiceDataEvent`) | Scans 64 pre-allocated `StreamPool` slots with separate `bindingSeq` & `paramSeq` SeqLocks, processes per-client `VoiceChain`, updates relaxed atomic meters. | **Zero** alloc, **zero** mutex, **zero** TS3 SDK calls |
| **TS3 Capture Audio Thread** (`onEditCapturedVoiceDataEvent`) | Reads outgoing `EnhancerParams` via wait-free `outgoingSeq_` SeqLock, processes `OutgoingChain()`, sets bit 0 (`*edited |= 1`) only when enabled while preserving bit 1 (`0x2` transmit flag). | **Zero** alloc, **zero** mutex, **zero** TS3 SDK calls |
| **Control / Qt Thread** | Handles join/leave/rename/tab events, maps `CLIENT_UNIQUE_IDENTIFIER` to slots, triggers non-blocking UI refresh messages. | Control mutex only |
| **Dedicated Win32 UI Thread** (`UiThread`) | Owns dual-mode **Incoming Users** / **My Microphone** console, polls `MeterSnapshot` atomics at 20 Hz, persists `settings.json` atomically. | Never blocks TeamSpeak's Qt thread |

## Race-Free Shutdown & Stack Safety

- `StreamPool::slots_` is allocated once on the heap at construction (`std::unique_ptr`), keeping `StreamPool` tiny on caller stacks while keeping audio callbacks strictly allocation-free.
- `SpectralDenoiser` shares immutable `static` FFT/sqrt-Hann lookup tables across all 64 slots.
- `PluginLifecycle::Shutdown()` clears `std::atomic<StreamPool*> g_audioPool` with `release` semantics and waits until `g_audioInFlight` hits `0` before destroying any state.
