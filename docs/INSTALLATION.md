# Installation & Studio Setup Guide

## Installation

1. Close **TeamSpeak 3** completely.
2. Copy `ts3_voice_enhancer.dll` (x64) into `%APPDATA%\TS3Client\plugins`.
3. Launch TeamSpeak 3 (64-bit, `3.6.0+` / Plugin API `26`).
4. Go to **Tools → Options → Addons** (`Alt+P`) and enable **TS3 Voice Enhancer**.

## Mode 1: Incoming Users (Per-User Clarity & Leveling)

- Open **Plugins → TS3 Voice Enhancer → Open Voice Enhancer...**
- Stay on the **Incoming Users** tab:
  - Select **Global Defaults** to tune the baseline for all speakers.
  - Or right-click any user in TeamSpeak → **Voice Enhancer: Configure User...** to save a custom profile keyed by their persistent `CLIENT_UNIQUE_IDENTIFIER`.
- Toggle **A/B: ENHANCED / BYPASSED** anytime to hear the instant before/after difference.

## Mode 2: My Microphone (Outgoing Broadcast Quality)

> **Important:** `onEditCapturedVoiceDataEvent` runs *after* TeamSpeak's built-in capture preprocessors. To avoid double-processing artifacts:
> 1. Open **Tools → Options → Capture** in TeamSpeak.
> 2. Under **Digital Signal Processing**, turn **OFF** **Remove background noise**.
> 3. *(Optional)* Turn **OFF** **Typing attenuation** so TS3 does not duck your speech while typing.
> 4. If you wear headphones, keep **Echo cancellation** and **Echo reduction (Ducking)** **OFF** *(enable them only if you use speakers)*.

Then inside **TS3 Voice Enhancer → My Microphone**:
1. Click **Calibrate Room Noise (2s)** and stay silent for 2 seconds so the FFT denoiser learns your fan/AC/hiss floor accurately (a live progress bar fills inside the button).
2. Choose **Broadcast** (or **Studio**) preset pill.
3. Toggle the switch in the status card to **ENABLED** and make sure **A/B** says **Enhanced** (not **Bypassed**).
4. Click **Begin Test** in **Options → Capture** (or talk in a channel) to verify the status badge turns green (**ACTIVE**) with live `IN`, `OUT`, `NR` (Noise Reduction), and `GR` (Comp + Limiter) meters.
5. Use **Plugins → TS3 Voice Enhancer → Toggle My Mic Enhancer** for quick toggling.

## Persistent Data & Logs

- Settings: `%APPDATA%\TS3Client\plugins\ts3_voice_enhancer\settings.json` (schema v2; automatically upgrades v1 files)
- Logs: `%APPDATA%\TS3Client\plugins\ts3_voice_enhancer\ts3ve.log` (rotating at 512 KB)
