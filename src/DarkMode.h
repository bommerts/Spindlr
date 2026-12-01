#pragma once

// Lightweight dark-mode helpers used by Spindlr's owner-painted UI.
//
// We intentionally stick to documented Win32 surface area:
//   - DwmSetWindowAttribute(DWMWA_USE_IMMERSIVE_DARK_MODE) for title bars
//   - SetWindowTheme(L"DarkMode_Explorer") for system controls (combobox
//     dropdown, edit borders, list view scrollbars)
//
// We deliberately avoid the undocumented uxtheme ordinals
// (SetPreferredAppMode, AllowDarkModeForWindow, etc.): they can produce nicer
// results on Windows 10, but they can break across builds without warning.

#include <windows.h>

#include "Config.h"

namespace spindlr {

// Reads HKCU\...\Themes\Personalize\AppsUseLightTheme. Returns true if dark.
bool IsSystemDark();

// Resolve a user theme preference to a concrete dark/light decision.
bool ResolveDark(Theme theme);

// Toggle the dark/light immersive title bar for a top-level window.
// No-op on builds where DWMWA_USE_IMMERSIVE_DARK_MODE is unsupported.
void EnableDarkTitleBar(HWND hwnd, bool dark);

// Apply the "DarkMode_Explorer" or "Explorer" theme to a child control so
// that its non-client elements (combobox dropdown arrow, edit border, list
// view scrollbar, etc.) respect the chosen mode.
void ApplyDarkExplorerTheme(HWND hwnd, bool dark);

// Cached HBRUSHes for the chosen mode. Owned by the module; never destroy.
struct ThemeBrushes {
    HBRUSH bg;        // window/dialog background
    HBRUSH ctlBg;     // edit/combobox background
    COLORREF bgColor;
    COLORREF ctlBgColor;
    COLORREF fg;      // primary foreground (labels, edit text)
    COLORREF subFg;   // secondary foreground (descriptions)
    COLORREF border;  // owner-drawn button border
    COLORREF accent;  // default-button accent
};

const ThemeBrushes& GetThemeBrushes(bool dark);

} // namespace spindlr
