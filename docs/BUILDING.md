# Building from Source

## Requirements

- Windows 10/11 (x64)
- Visual Studio 2022 (or Build Tools 2022) with **Desktop development with C++**
- CMake 3.20+ (bundled inside Visual Studio 2022 Build Tools)
- Git (CMake `FetchContent` downloads pinned TeamSpeak 3 Client Plugin SDK headers automatically if not provided locally)

## Configure, Build, and Test

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

Output plugin binary:
`build\Release\ts3_voice_enhancer.dll`

The MSVC runtime is statically linked (`/MT`), so end users do **not** need to install the VC++ Redistributable.

## Options

| CMake Option | Default | Purpose |
| :--- | :---: | :--- |
| `TS3VE_BUILD_PLUGIN` | `ON` | Build `ts3_voice_enhancer.dll` (requires TS3 SDK headers) |
| `TS3VE_BUILD_TESTS` | `ON` | Build `DspTests`, `MiniJsonTests`, and `SettingsTests` |
| `TS3_SDK_DIR` | `external/ts3client-pluginsdk` | Override local SDK path for offline builds |
