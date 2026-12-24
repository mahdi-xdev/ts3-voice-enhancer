# TS3 Voice Enhancer

> **English:** Strictly native, real-time **per-user** incoming voice clarity, leveling, noise gate, and soft-limiter plugin for **TeamSpeak 3** (`API 26`) — pure `C++17` DSP math and native Win32 UI inside a single DLL, with zero ML models, zero external audio libraries, and zero game injection.
>
> **فارسی:** پلاگین کاملاً بومی، سبک و بلادرنگ برای بهبود کیفیت و بالانس **صدای ورودی هر کاربر به‌صورت مستقل** در **TeamSpeak 3** (`API 26`)؛ پیاده‌سازی‌شده با `C++17` خالص و رابط کاربری بومی Win32 در یک فایل `DLL` مستقل — بدون مدل ML، بدون کتابخانه صوتی خارجی و بدون تزریق کد.

---

## Status / وضعیت

Under active development for **v1.0.0** (Per-User Incoming Voice Enhancement).  
**v1.1.0** will reuse the same shared `ts3ve_dsp` core for Outgoing Microphone enhancement.

## Architecture Principles

- **Shared DSP Core (`ts3ve_dsp`)**: Independent of TeamSpeak SDK, zero dynamic allocation and zero locks inside `Process()`, denormal & NaN safe, unit-tested standalone with `CTest`.
- **Zero Runtime Dependencies**: Static MSVC runtime (`/MT`), custom zero-dependency RFC 8259 JSON parser/writer, native Win32 controls & owner-drawn RMS meters.
- **Persistent Per-User Profiles**: Stored by `CLIENT_UNIQUE_IDENTIFIER` (resolved on the control thread, never on the audio thread).

## License

MIT License — see [LICENSE](LICENSE).
