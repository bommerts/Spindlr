#pragma once

#include <windows.h>
#include <shellapi.h>
#include <string>

namespace spindlr {

// Custom window message used by the tray icon to forward shell notifications.
// (Application-defined messages must be in the WM_APP..0xBFFF range.)
constexpr UINT WM_SPINDLR_TRAY = WM_APP + 1;

// Menu command IDs for the tray context menu.
enum TrayMenuCommand : UINT {
    IDM_TRAY_SHOW     = 1001,
    IDM_TRAY_SETTINGS = 1002,
    IDM_TRAY_ABOUT    = 1003,
    IDM_TRAY_EXIT     = 1004,
};

// Thin RAII wrapper around Shell_NotifyIcon. Owns the tray icon for the
// lifetime of the object; ensures the icon is removed on destruction.
class TrayIcon {
public:
    explicit TrayIcon(decltype(&Shell_NotifyIconW) notify = Shell_NotifyIconW) : notify_(notify) {}
    ~TrayIcon();

    TrayIcon(const TrayIcon&) = delete;
    TrayIcon& operator=(const TrayIcon&) = delete;

    // Add the icon to the notification area. The owner window will receive
    // WM_SPINDLR_TRAY messages for clicks/menu/etc.
    bool Add(HWND ownerWnd, HICON icon, const std::wstring& tooltip);

    // Re-add the icon after Explorer restarts (TaskbarCreated broadcast).
    bool Restore();
    void RetryIfMissing(ULONGLONG now = GetTickCount64());

    // Replace the displayed icon (e.g. idle <-> active flash).
    // No-op if the same icon is already active.
    bool SetIcon(HICON icon);

    // Update the hover tooltip text. No-op if unchanged.
    bool SetTooltip(const std::wstring& tooltip);

    // Show a balloon notification.
    bool ShowBalloon(const std::wstring& title, const std::wstring& body);

    // Remove the icon from the notification area.
    void Remove();

    // Display the right-click context menu at the cursor position.
    void ShowContextMenu(HWND ownerWnd);

private:
    decltype(&Shell_NotifyIconW) notify_;
    NOTIFYICONDATAW data_{};
    ULONGLONG retryAfter_ = 0;
    bool added_ = false;
};

} // namespace spindlr
