# Installation & Usage

## Installation

1. Close **TeamSpeak 3** completely.
2. Copy `ts3_voice_enhancer.dll` (x64) into `%APPDATA%\TS3Client\plugins`.
3. Launch TeamSpeak 3 (64-bit, `3.6.0+` / Plugin API `26`).
4. Go to **Tools → Options → Addons** (`Alt+P`) and enable **TS3 Voice Enhancer**.

## Usage

- **Open Settings:** `Plugins → TS3 Voice Enhancer → Open Voice Enhancer...`
- **Quick A/B Comparison:** `Plugins → TS3 Voice Enhancer → Toggle Global A/B Bypass` (or click the **A/B: ENHANCED / BYPASSED** button in Settings)
- **Per-User Profile:** Right-click any user in TeamSpeak → **Voice Enhancer: Configure User...**
- **Reset User:** Right-click the user → **Voice Enhancer: Reset User Profile**

## Persistent Data & Logs

- Settings: `%APPDATA%\TS3Client\plugins\ts3_voice_enhancer\settings.json`
- Logs: `%APPDATA%\TS3Client\plugins\ts3_voice_enhancer\ts3ve.log` (rotating at 512 KB)

If `settings.json` is ever corrupted manually, the plugin preserves it as `settings.json.corrupt.bak` and restores safe defaults automatically.

## Troubleshooting

- **Plugin doesn't load:** Ensure you are using **64-bit TeamSpeak 3** supporting **API 26** and that the DLL is directly in `%APPDATA%\TS3Client\plugins\ts3_voice_enhancer.dll`.
- **No sound change for a user:** Verify **Enable Enhancement** is checked, **A/B Bypass** is off, and the user is in your current channel. Check `ts3ve.log` for initialization messages.
