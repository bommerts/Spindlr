#pragma once

// Borderless popup that anchors above the tray icon and shows:
//   - Header: live system-total disk B/s
//   - Sparkline: 60-second history of system-total
//   - ListView: top processes by total disk I/O
//   - Per-disk panel: one line per PhysicalDisk instance
//
// The popup auto-dismisses when it loses focus (click-away) or when
// the user presses Escape. Updates are pushed directly whenever a new
// PDH sample arrives while the popup is visible.

#include <windows.h>
#include <commctrl.h>

#include <cstdint>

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

    // Position near the tray icon and show it (or toggle closed if fromTrayClick
    // and the popup was just dismissed by clicking the tray icon).
    void ShowNearTray(HWND trayOwner, bool fromTrayClick = false);

    void Hide();

    bool IsVisible() const { return hwnd_ && IsWindowVisible(hwnd_) != FALSE; }

    // Push a newly collected sample to the popup if it is currently visible.
    void OnNewSample();

    HWND Handle() const { return hwnd_; }

    // Update the color scheme. Re-tints the ListView and triggers a repaint.
    void SetTheme(Theme theme);

private:
    static LRESULT CALLBACK WndProcThunk(HWND, UINT, WPARAM, LPARAM);
    LRESULT WndProc(UINT msg, WPARAM wParam, LPARAM lParam);

    int  Scale(int px) const;
    void RebuildFonts();
    void UpdateColumnWidths();
    void OnPaint();
    void RefreshData();
    void RefreshDisks();
    void LayoutChildren();
    void ReleaseBackBuffer();
    RECT ComputeAnchor(HWND trayOwner) const;

    DiskCounters& counters_;
    HWND          hwnd_               = nullptr;
    HWND          listView_           = nullptr;
    HWND          diskView_           = nullptr;
    HWND          headerHwnd_         = nullptr;
    HFONT         font_               = nullptr;
    HFONT         fontBold_           = nullptr;
    HBITMAP       backBmp_            = nullptr;
    int           backW_              = 0;
    int           backH_              = 0;
    UINT          dpi_                = 96;
    Theme         theme_              = Theme::System;
    bool          dark_               = false;
    ULONGLONG     lastDeactivateTick_ = 0;
};

} // namespace spindlr
