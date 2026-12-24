# Building from Source

## Requirements

- Windows 10/11 (x64)
- Visual Studio 2022 (or Build Tools 2022) with **Desktop development with C++**
- CMake 3.20+ (bundled inside Visual Studio 2022 Build Tools)
- Git (CMake `FetchContent` downloads pinned TeamSpeak 3 Client Plugin SDK headers automatically unless overridden with `-DTS3_SDK_DIR=...`)

## Configure, Build, and Test

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

Outputs:
- Plugin DLL: `build\Release\ts3_voice_enhancer.dll` (static `/MT`, zero VC++ Redist required)
- Offline CLI: `build\Release\ts3ve_cli.exe`

## Using the Offline WAV CLI (`ts3ve_cli.exe`)

Test presets and tune voice clarity on real recordings without restarting TeamSpeak:

```powershell
.\build\Release\ts3ve_cli.exe --in my_mic.wav --out enhanced.wav --preset broadcast
.\build\Release\ts3ve_cli.exe --self-test --preset broadcast --out selftest.wav
```

Options: `--preset <natural|clarity|anti_boom|whisper_boost|studio|broadcast>`, `--denoise <0..1>`, `--no-denoise`.

## CMake Options

| Option | Default | Purpose |
| :--- | :---: | :--- |
| `TS3VE_BUILD_PLUGIN` | `ON` | Build `ts3_voice_enhancer.dll` |
| `TS3VE_BUILD_CLI` | `ON` | Build `ts3ve_cli.exe` offline WAV processor |
| `TS3VE_BUILD_TESTS` | `ON` | Build `DspTests`, `MiniJsonTests`, `SettingsTests`, `CliSelfTest` |
| `TS3_SDK_DIR` | `external/ts3client-pluginsdk` | Optional offline path to TS3 SDK headers |
