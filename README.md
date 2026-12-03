# Spindlr

A lightweight Windows tray utility that surfaces real-time disk I/O at a glance.

![Spindlr popup showing live disk activity, 60-second sparkline, top processes, and per-disk throughput](docs/screenshot.png)

- Tray icon flashes amber whenever the disk is busy (optional, configurable threshold)
- Single-click reveals a popup with the top processes by disk I/O, a 60-second sparkline, and per-physical-disk breakdown
- Optional balloon notifications when sustained high I/O is detected
- Native Light, Dark, and Follow System themes with live Windows theme switching
- Pure C++ / Win32, static CRT, no .NET runtime or VC++ redistributable needed, runs as a standard user

## Downloads

Prebuilt x64 releases are available on the [Releases](https://github.com/bommerts/Spindlr/releases) page:

- **Installer (`Spindlr-x.y.z-x64-Setup.exe`)**: Installs for the current user (or all users), adds Start Menu / optional Desktop shortcuts, and optionally enables startup with Windows.
- **Portable executable (`Spindlr-x.y.z-x64-Portable.exe`)**: Single standalone `.exe`, run directly with no installation.
- **Portable archive (`Spindlr-x.y.z-x64-Portable.zip`)**: Includes `portable.flag` so `config.ini` is stored right beside `spindlr.exe` instead of `%APPDATA%\Spindlr\`.

## Building

Requirements:
- Windows 10 22H2+ or Windows 11
- Visual Studio 2022/2026 (Build Tools or full IDE) with the **Desktop development with C++** workload
- CMake 3.20+ (`winget install Kitware.CMake`)
- Optional for installer packaging: Inno Setup 6 (`winget install JRSoftware.InnoSetup`)

```powershell
cmake --preset msvc-x64-release
cmake --build --preset msvc-x64-release
```

The output binary lands in `build\msvc-x64-release\Release\spindlr.exe`.

To build release packages (Installer `.exe`, Portable `.exe`, Portable `.zip`, and `SHA256SUMS.txt`):

```powershell
powershell -ExecutionPolicy Bypass -File .\packaging\package.ps1
```

## License

Spindlr is licensed under the [PolyForm Noncommercial License 1.0.0](LICENSE).

In short:
- Free to use, modify, and redistribute for any **noncommercial** purpose (personal use, hobby projects, research, education, nonprofits, etc.).
- You may **not** sell this software, or sell any product or service that includes this code, without a separate commercial license.

If you would like to use Spindlr commercially, please contact me to arrange a license.

Copyright (c) 2026 Joe Farrell. All rights reserved.
