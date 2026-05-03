// Programmatically generated tray icons.
//
// Renders two simple icons at runtime so we don't need to ship .ico files
// for the v0.1 build. Designed to read like a classic disk activity LED:
//   - Idle:   thin dim gray ring with a transparent center ("light off").
//   - Active: bright amber filled disc with a darker rim ("light on").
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
