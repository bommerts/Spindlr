// Programmatically generated tray icons.
//
// Renders two simple icons at runtime so we don't need to ship .ico files
// for the v0.1 build. Each icon is a filled circle with a thin border:
//   - Idle:   dim gray
//   - Active: bright blue
//
// Returned HICONs are owned by the caller and must be freed with DestroyIcon.

#pragma once

#include <windows.h>

namespace spindlr {

enum class TrayIconStyle {
    Idle,
    Active,
};

// Create an icon at the given square size (typically 16, 20, 24 or 32).
// Returns nullptr on failure.
HICON CreateTrayIcon(TrayIconStyle style, int sizePx);

} // namespace spindlr
