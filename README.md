# Spindlr

A lightweight Windows tray utility that surfaces real-time disk I/O at a glance.

![Spindlr v0.2.0 popup showing the disk graph, processes and per-disk throughput](docs/screenshot.png)

*Screenshot from v0.2.0. The current version uses disk-only process readings.*

- Tray icon flashes amber whenever the disk is busy (optional, configurable threshold)
- Single-click reveals a popup with the top processes by disk I/O, a 60-second graph, and a scrollable list of physical disks
- Optional notifications when every reading exceeds the chosen threshold for the specified time
- Native Light, Dark, and Follow System themes with live Windows theme switching
- Pure C++ / Win32, static CRT, no .NET runtime or VC++ redistributable needed, runs as a standard user

Windows supplies the physical disk totals independently from each process's disk usage. Spindlr uses the disk counters in the native Windows process information extension. If these are unavailable, the popup says so and continues monitoring the disks. New processes need two readings, and short-lived processes can finish between readings.

## Downloads

Prebuilt x64 releases are available on the [Releases](https://github.com/bommerts/Spindlr/releases) page:

- **Installer (`Spindlr-x.y.z-x64-Setup.exe`)**: Installs for the current user (or all users), adds Start Menu / optional Desktop shortcuts, and optionally enables startup with Windows.
- **Portable executable (`Spindlr-x.y.z-x64-Portable.exe`)**: Single standalone `.exe`, run directly with no installation.
- **Portable archive (`Spindlr-x.y.z-x64-Portable.zip`)**: Includes `portable.flag` so `config.ini` is stored right beside `spindlr.exe` instead of `%APPDATA%\Spindlr\`.

## Building

Requirements:
- Windows 10 22H2+ or Windows 11
- Visual Studio 2026 (Build Tools or full IDE) with the **Desktop development with C++** workload
- CMake 4.2+ (`winget install Kitware.CMake`)
- Optional for installer packaging: Inno Setup 6 (`winget install JRSoftware.InnoSetup`)

```powershell
cmake --preset msvc-x64-release
cmake --build --preset msvc-x64-release
ctest --test-dir build\msvc-x64-release -C Release --output-on-failure
```

The tests include a temporary 4 MB disk write to check process attribution. The file is removed automatically.

For Visual Studio 2022, use CMake 3.21+ and configure a separate build without the 2026 presets.

```powershell
cmake -S . -B build/vs2022 -G "Visual Studio 17 2022" -A x64
cmake --build build/vs2022 --config Release
ctest --test-dir build/vs2022 -C Release --output-on-failure
```

The preset output binary lands in `build\msvc-x64-release\Release\spindlr.exe`.

With the Visual Studio 2026 presets, build the release packages (Installer `.exe`, Portable `.exe`, Portable `.zip`, and `SHA256SUMS.txt`):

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
