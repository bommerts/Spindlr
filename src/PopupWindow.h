#pragma once

// Borderless layered popup that anchors above the tray icon and shows
// the sparkline, top-process ListView, and per-disk panel.
// Implementation deferred to Phase 4.

#include <windows.h>

namespace spindlr {

class DiskCounters;

class PopupWindow {
public:
    explicit PopupWindow(DiskCounters& counters);
    ~PopupWindow();

    PopupWindow(const PopupWindow&) = delete;
    PopupWindow& operator=(const PopupWindow&) = delete;

    bool Create(HINSTANCE hInstance);
    void ShowNearTray();
    void Hide();

private:
    DiskCounters& counters_;
    HWND          hwnd_ = nullptr;
};

} // namespace spindlr
