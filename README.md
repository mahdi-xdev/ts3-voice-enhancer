# TS3 Voice Enhancer

[![Build & Test](https://github.com/mahdi-xdev/ts3-voice-enhancer/actions/workflows/ci.yml/badge.svg)](https://github.com/mahdi-xdev/ts3-voice-enhancer/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
![C++17](https://img.shields.io/badge/C%2B%2B-17-00599C?logo=cplusplus&logoColor=white)
![Platform](https://img.shields.io/badge/Platform-Windows%20x64-0078D6?logo=windows&logoColor=white)
![TeamSpeak API](https://img.shields.io/badge/TeamSpeak%203-API%2026-2580C3)

> **English:** Strictly native, real-time **per-user** incoming voice clarity, auto-leveling, noise gate, and soft-limiter plugin for **TeamSpeak 3** (`API 26`) — pure `C++17` DSP math, custom zero-dependency RFC 8259 JSON parser, and native Win32 UI inside a single DLL (`~493 KB`). Zero ML models, zero external audio libraries, zero VC++ Redistributable required, and zero game injection.
>
> **فارسی:** پلاگین کاملاً بومی، سبک و بلادرنگ برای بهبود کیفیت و بالانس **صدای ورودی هر کاربر به‌صورت مستقل** در **TeamSpeak 3** (`API 26`)؛ پیاده‌سازی‌شده با `C++17` خالص، پارسر `JSON` بومی بدون وابستگی و رابط کاربری کاملاً نیتیو `Win32` در یک فایل `DLL` مستقل (حدود `493 KB`) — بدون مدل ML، بدون کتابخانه صوتی خارجی، بدون نیاز به VC++ Redistributable و بدون هیچ‌گونه تزریق کد.

---

## Highlights / ویژگی‌های کلیدی

- **Per-User Incoming Voice Processing (v1.0)** — Hooks `onEditPlaybackVoiceDataEvent` (`48 kHz / 16-bit PCM`) before mixing, giving every speaker their own independent DSP chain and persistent profile saved by `CLIENT_UNIQUE_IDENTIFIER`.
- **Pure Native C++17 DSP Pipeline** — Input Trim, RBJ Biquad **High-Pass**, **De-Mud (280 Hz)**, **Voice Clarity (3.2 kHz)**, **Low-Pass**, **Hysteresis Noise Gate / Downward Expander**, **Speech-Aware RMS Auto-Leveler** (never boosts silence/hiss), and **C¹ Soft-Knee Peak Limiter**.
- **Built-In Vocal Presets** — `Natural`, `Clarity`, `Anti-Boom`, `Whisper Boost`, `Studio`, and `Custom`.
- **Real-Time Safe & Lock-Free** — Pre-allocated 64-slot `StreamPool` with dual **SeqLocks** (separate identity binding vs. slider parameter updates so dragging sliders never drops audio frames), zero heap allocation, zero locks, zero I/O, and zero TS3 SDK calls in the audio callback.
- **Click-Free A/B Bypass** — 5 ms dry/wet crossfade ramp for instant before/after comparison from the Settings window or global plugin menu.
- **Strictly Native & Lightweight** — Single static-CRT (`/MT`) DLL, custom RFC 8259 JSON parser/serializer, and native Win32 Per-Monitor-DPI-aware Settings window with double-buffered 20 Hz RMS/GR meters.

---

## Performance Snapshot

Measured by `ts3ve_dsp_tests` (Release x64, MSVC 19.44, `/fp:precise`):

- **20 seconds of audio** (`1000 × 960` mono frames @ 48 kHz) processed in **~108–136 ms** (**~0.54%–0.68% of 1 CPU core**).
- **1000 / 1000 slot hits** under continuous concurrent parameter-writer stress testing.

---

## Quick Start (English)

### Installation
1. Close **TeamSpeak 3** completely.
2. Copy `ts3_voice_enhancer.dll` (x64) to `%APPDATA%\TS3Client\plugins`.
3. Open TeamSpeak 3 → **Tools → Options → Addons** (`Alt+P`) → enable **TS3 Voice Enhancer** (API 26).
4. Open **Plugins → TS3 Voice Enhancer → Open Voice Enhancer...** (or right-click any user → **Voice Enhancer: Configure User...**).

### Build from Source (Windows x64)
```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```
Output binary: `build\Release\ts3_voice_enhancer.dll`

---

## راهنمای سریع (فارسی)

1. برنامه **TeamSpeak 3** (نسخه ۶۴ بیتی `3.6.0+` / API 26) را ببندید.
2. فایل `ts3_voice_enhancer.dll` را در مسیر `%APPDATA%\TS3Client\plugins` کپی کنید.
3. وارد `Tools → Options → Addons` (`Alt+P`) شوید و پلاگین **TS3 Voice Enhancer** را فعال کنید.
4. از منوی `Plugins → TS3 Voice Enhancer → Open Voice Enhancer...` می‌توانید **Global Defaults** یا با کلیک راست روی هر کاربر پروفایل اختصاصی او را تنظیم کنید (و با دکمه `A/B` در لحظه تفاوت قبل و بعد را بشنوید).

---

## Known Limitations / محدودیت‌ها

- Classical real-time DSP dramatically improves volume imbalance, muffled/boomy tone, background hiss between sentences, and loud clipping peaks — however, it **cannot reconstruct lost harmonics** from severely distorted hardware microphones, very low Opus bitrates, or heavy packet loss.

## Roadmap

- **v1.0.0 (Current):** Incoming Per-User Voice Enhancement (`onEditPlaybackVoiceDataEvent`), shared `ts3ve_dsp` core, persistent UID profiles, native Win32 UI + live meters.
- **v1.1.0 (Planned):** Reuse the shared `ts3ve_dsp` core for **Outgoing Microphone** processing (`onEditCapturedVoiceDataEvent`), hotkeys, and optional per-user input/output test tone preview.

## Documentation & Security

- [Architecture](docs/ARCHITECTURE.md) · [DSP Design](docs/DSP_DESIGN.md) · [Building](docs/BUILDING.md) · [Installation](docs/INSTALLATION.md)
- [Security Policy](SECURITY.md) · [Third-Party Notices](THIRD_PARTY_NOTICES.md) · [MIT License](LICENSE)
