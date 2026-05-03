#include "PopupWindow.h"

#include "DiskCounters.h"

namespace spindlr {

PopupWindow::PopupWindow(DiskCounters& counters) : counters_(counters) {}
PopupWindow::~PopupWindow() = default;

bool PopupWindow::Create(HINSTANCE /*hInstance*/) {
    // Phase 4: register class, create layered popup, add ListView + sparkline.
    return true;
}

void PopupWindow::ShowNearTray() {
    // Phase 4: anchor with Shell_NotifyIconGetRect, ShowWindow.
}

void PopupWindow::Hide() {
    if (hwnd_) ShowWindow(hwnd_, SW_HIDE);
}

} // namespace spindlr
