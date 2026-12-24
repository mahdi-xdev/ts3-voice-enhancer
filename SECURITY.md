# Security Policy

## Scope & Guarantees

TS3 Voice Enhancer is a strictly native, local-only TeamSpeak 3 Client plugin DLL (`API 26`).

- **No network access:** The plugin never opens sockets, sends telemetry, or transmits audio anywhere.
- **No game injection:** No DirectX/OpenGL/Vulkan hooks, no DLL injection, and no memory reading of other processes.
- **No ML/external binaries:** Pure C++17 DSP math and native Win32 UI inside a single DLL.
- **Strict bounds & real-time safety:** Audio callbacks perform zero dynamic allocation, zero locks, and zero blocking I/O. Incoming JSON settings files are parsed with strict depth limits and full parameter range clamping.

## Reporting a Vulnerability

Please report security issues privately by opening a GitHub Security Advisory on this repository or contacting the maintainer listed on the GitHub profile (`mahdi-xdev`).
