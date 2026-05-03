# Spindlr

A lightweight Windows tray utility that surfaces real-time disk I/O at a glance.

- Tray icon flashes whenever the disk is busy (optional)
- Single-click reveals a popup with the top processes by disk I/O, a 60-second sparkline, and per-physical-disk breakdown
- Optional toast/balloon notifications when sustained high I/O is detected

Pure C++ / Win32, single ~1 MB executable, no installer required, runs as a standard user.

## Status

Early scaffolding. See [src/](src/) for the in-progress implementation.

## Building

Requirements:
- Windows 10 22H2+ or Windows 11
- Visual Studio 2022/2026 (Build Tools or full IDE) with the **Desktop development with C++** workload
- CMake 3.20+ (`winget install Kitware.CMake` if not already installed)

```powershell
cmake --preset msvc-x64-release
cmake --build --preset msvc-x64-release
```

The output binary lands in `build\msvc-x64-release\spindlr.exe`.

## Phases

1. Skeleton & tray presence
2. PDH data layer
3. Tray flash indicator
4. Popup window (top processes + sparkline + per-disk)
5. Sustained-I/O notifications
6. Settings dialog & persistence
7. Polish & packaging

## License

Spindlr is licensed under the [PolyForm Noncommercial License 1.0.0](LICENSE).

In short:
- ✅ Free to use, modify, and redistribute for any **noncommercial** purpose — personal use, hobby projects, research, education, nonprofits, etc.
- ❌ You may **not** sell this software, or sell any product or service that includes this code, without a separate commercial license.

If you'd like to use Spindlr commercially, please contact me to arrange a license.

© 2026 Joe Farrell. All rights reserved.
