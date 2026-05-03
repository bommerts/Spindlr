#pragma once

// Borderless popup that anchors above the tray icon and shows:
//   - Header: live system-total disk B/s
//   - Sparkline: 60-sample history of system-total
//   - ListView: top processes by total disk I/O
//   - Per-disk panel: one line per PhysicalDisk instance
//
// The popup auto-dismisses when it loses focus (click-away) or when
// the user presses Escape. Refreshing of the contents is driven by
// SetTimer when the popup is visible.

#include <windows.h>
#include <commctrl.h>

#include "Config.h"

namespace spindlr {

class DiskCounters;

class PopupWindow {
public:
    explicit PopupWindow(DiskCounters& counters);
    ~PopupWindow();

    PopupWindow(const PopupWindow&)            = delete;
    PopupWindow& operator=(const PopupWindow&) = delete;

    // Register the window class and create the (initially hidden) popup.
    bool Create(HINSTANCE hInstance);

    // Position near the tray icon and show it. The owning HWND should be the
    // hidden message-only window that owns the tray icon (used for
    // Shell_NotifyIconGetRect to find the icon rectangle).
    void ShowNearTray(HWND trayOwner);

    void Hide();

    HWND Handle() const { return hwnd_; }

    // Update the colour scheme. Re-tints the ListView and triggers a repaint.
    void SetTheme(Theme theme);

private:
    static LRESULT CALLBACK WndProcThunk(HWND, UINT, WPARAM, LPARAM);
    LRESULT WndProc(UINT msg, WPARAM wParam, LPARAM lParam);

    void OnPaint();
    void RefreshData();
    void LayoutChildren();
    RECT ComputeAnchor(HWND trayOwner) const;

    DiskCounters& counters_;
    HWND          hwnd_       = nullptr;
    HWND          listView_   = nullptr;
    HFONT         font_       = nullptr;
    HFONT         fontBold_   = nullptr;
    Theme         theme_      = Theme::System;
    bool          dark_       = false;

    static constexpr UINT_PTR kRefreshTimer   = 100;
    static constexpr UINT     kRefreshTimerMs = 500;
};

} // namespace spindlr
