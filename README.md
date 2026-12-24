# TS3 Voice Enhancer

[![Build & Test](https://github.com/mahdi-xdev/ts3-voice-enhancer/actions/workflows/ci.yml/badge.svg)](https://github.com/mahdi-xdev/ts3-voice-enhancer/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
![C++17](https://img.shields.io/badge/C%2B%2B-17-00599C?logo=cplusplus&logoColor=white)
![Platform](https://img.shields.io/badge/Platform-Windows%20x64-0078D6?logo=windows&logoColor=white)
![TeamSpeak API](https://img.shields.io/badge/TeamSpeak%203-API%2026-2580C3)

> **English:** Strictly native, real-time studio voice enhancement plugin for **TeamSpeak 3** (`API 26`) — bringing **both incoming users (per-user UID profiles)** and **your own outgoing microphone** to crisp, balanced, low-noise broadcast quality using pure `C++17` DSP math, a custom 512-pt FFT spectral noise suppressor, a zero-dependency RFC 8259 JSON parser, and a native Win32 studio console inside a single `~533 KB` DLL. Zero ML models, zero external audio libraries, zero VC++ Redistributable required, and zero game injection.
>
> **فارسی:** پلاگین کاملاً بومی، سبک و بلادرنگ برای رسیدن **هم صدای خودت (میکروفون خروجی)** و **هم صدای دریافتی هر کاربر (به‌صورت مستقل)** به کیفیت واضح، بالانس و کم‌نویز استودیویی در **TeamSpeak 3** (`API 26`)؛ پیاده‌سازی‌شده با `C++17` خالص، حذف نویز طیفی تطبیقی FFT بومی، پارسر `JSON` اختصاصی بدون وابستگی و کنسول بومی `Win32` در یک فایل `DLL` مستقل (حدود `533 KB`) — بدون مدل ML، بدون کتابخانه صوتی خارجی، بدون نیاز به VC++ Redistributable و بدون تزریق کد.

---

## Highlights / ویژگی‌های کلیدی

- **Dual-Direction Dark Studio Console (`v1.1.0`)**
  - **Live Status & Simple/Advanced Views:** Opens in a clean dark theme matching TeamSpeak 3 with a real-time **ACTIVE / STANDBY / BYPASSED / OFF** indicator (callback age + processed frames), 6 one-click preset pills, 3 quick macro sliders, and a toggleable **Advanced DSP** view (all 8 stages & 14 sliders).
  - **Incoming Users:** Hooks `onEditPlaybackVoiceDataEvent` (`48 kHz / 16-bit PCM`) per remote speaker, storing profiles persistently by `CLIENT_UNIQUE_IDENTIFIER`.
  - **My Microphone (Outgoing):** Hooks `onEditCapturedVoiceDataEvent` (`*edited |= 1`, preserving bit 1 transmit flag), disabled by default until you turn off TS3's built-in **Remove background noise**, with **2-second room noise calibration** progress bar.
- **Pure Native C++17 Studio DSP Chain**
  `Input Trim → HPF → FFT Spectral Denoise → Hysteresis Noise Gate → Warmth Low-Shelf → De-Mud (280 Hz) → Clarity (3.2 kHz) → LPF → Split-Band De-Esser (6.2 kHz) → Speech-Aware Auto-Leveler → Soft-Knee Vocal Compressor → O(1) Lookahead Limiter → 5 ms A/B Crossfade`
- **Built-In Presets:** `Natural`, `Clarity`, `Anti-Boom`, `Whisper Boost`, `Studio`, `Broadcast`, and `Custom`.
- **Real-Time Safe & Lock-Free:** 64 pre-allocated heap slots (`StreamPool`) with dual **SeqLocks** (`bindingSeq` vs. `paramSeq`), zero heap allocation and zero mutexes on audio threads, and lock-free `g_audioInFlight` shutdown drain.
- **Strictly Native:** Only 6 core Windows OS DLL dependencies (`COMCTL32`, `GDI32`, `USER32`, `SHELL32`, `ole32`, `KERNEL32`) — no `VCRUNTIME140.dll`, no `MSVCP140.dll`, no WebView, no ML runtime.
- **Offline WAV Processor CLI (`ts3ve_cli.exe`):** Process real 16-bit PCM `.wav` recordings through the exact same DSP engine with RMS/Peak/Noise-Floor/CPU reporting.

---

## Measured Benchmarks (Release x64, MSVC 19.44, `/fp:precise`)

- **Spectral Noise Suppressor (`DspTests`):** Stationary noise floor tracked at **`-30.7 dBFS`** (actual `-30.8 dBFS`), **`17.99 dB` noise drop**, **`-1.67 dB` speech delta** (**`+16.3 dB` SNR gain**), unity COLA error `< 1e-4`.
- **Full Broadcast Chain (`20s` audio @ 48 kHz mono):** **`282–286 ms`** (**`~1.4%` of 1 CPU core**, `~70×` faster than real time).
- **StreamPool Contention Stress Test:** **`1000 / 1000` audio slot hits** under continuous writer contention.
- **Offline CLI Self-Test (`3s` noisy voice):** **`41.0 ms` (`73.1×` real time)**, `11.58 dB` tail noise drop with full Broadcast EQ/makeup active.

---

## Quick Start (English)

### Plugin Installation
1. Close **TeamSpeak 3** completely.
2. Copy `ts3_voice_enhancer.dll` (x64) to `%APPDATA%\TS3Client\plugins`.
3. Open TeamSpeak 3 → **Tools → Options → Addons** (`Alt+P`) → enable **TS3 Voice Enhancer** (`API 26`).
4. Open **Plugins → TS3 Voice Enhancer → Open Voice Enhancer...**.
5. For **My Microphone**, open **Tools → Options → Capture**, and under **Digital Signal Processing** turn OFF **Remove background noise** *(optionally turn OFF **Typing attenuation**; keep Echo options off if wearing headphones)*. Then click **Calibrate Room Noise (2s)**, select **Broadcast**, toggle **Enabled** ON, and use **Begin Test** in Capture (or speak in a channel) to watch the **ACTIVE** indicator turn green.

### Build & Test (Windows x64)
```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

### Offline WAV Test (`ts3ve_cli.exe`)
```powershell
.\build\Release\ts3ve_cli.exe --in mic_raw.wav --out mic_studio.wav --preset broadcast
```

---

## راهنمای سریع (فارسی)

1. برنامه **TeamSpeak 3** (نسخه ۶۴ بیتی `3.6.0+` / API 26) را ببندید.
2. فایل `ts3_voice_enhancer.dll` را در مسیر `%APPDATA%\TS3Client\plugins` کپی کنید.
3. از `Tools → Options → Addons` (`Alt+P`) پلاگین **TS3 Voice Enhancer** را فعال کنید.
4. در تب **Incoming Users** می‌توانید پروفایل جداگانه برای هر کاربر ذخیره کنید و در تب **My Microphone**:
   - ابتدا در `Tools → Options → Capture` زیر بخش **Digital Signal Processing** گزینه **Remove background noise** را خاموش کنید *(خاموش کردن **Typing attenuation** اختیاری است؛ اگر هدست/هدفون دارید گزینه‌های Echo هم خاموش بمانند)*.
   - ۲ ثانیه سکوت کنید و **Calibrate Room Noise (2s)** را بزنید.
   - پریست **Broadcast** (یا **Studio**) را انتخاب کرده و کلید **ENABLED** را روشن کنید.
   - برای دیدن عملکرد زنده، در همان صفحه Capture روی **Begin Test** کلیک کنید یا داخل چنل صحبت کنید تا نشانگر **ACTIVE** سبز شود.

---

## Known Limitations / محدودیت‌ها

- Classical real-time DSP excels at steady background noise (fans, AC, hum, mic hiss), loudness imbalance, harsh sibilance, boominess, muffled tone, and peak clipping. Extreme non-stationary impulse noise (mechanical keyboard clacks, barking) and severely distorted source hardware microphones or very low Opus bitrates cannot be fully reconstructed without source-side fixes.

## Documentation & Security

- [Architecture](docs/ARCHITECTURE.md) · [DSP Design](docs/DSP_DESIGN.md) · [Building](docs/BUILDING.md) · [Installation](docs/INSTALLATION.md)
- [Security Policy](SECURITY.md) · [Third-Party Notices](THIRD_PARTY_NOTICES.md) · [MIT License](LICENSE)
