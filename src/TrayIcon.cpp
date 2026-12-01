#include "TrayIcon.h"

#include <cwchar>

namespace spindlr {

TrayIcon::TrayIcon() {
    data_.cbSize = sizeof(NOTIFYICONDATAW);
}

TrayIcon::~TrayIcon() {
    Remove();
}

bool TrayIcon::Add(HWND ownerWnd, HICON icon, const std::wstring& tooltip) {
    ownerWnd_    = ownerWnd;
    lastIcon_    = icon;
    lastTooltip_ = tooltip;

    data_                  = {};
    data_.cbSize           = sizeof(NOTIFYICONDATAW);
    data_.hWnd             = ownerWnd;
    data_.uID              = 1;
    data_.uFlags           = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP;
    data_.uCallbackMessage = WM_SPINDLR_TRAY;
    data_.hIcon            = icon;
    data_.uVersion         = NOTIFYICON_VERSION_4;
    wcsncpy_s(data_.szTip, _countof(data_.szTip), tooltip.c_str(), _TRUNCATE);

    if (!Shell_NotifyIconW(NIM_ADD, &data_)) {
        return false;
    }
    added_ = true;

    // Opt into NOTIFYICON_VERSION_4 semantics (modern click handling).
    Shell_NotifyIconW(NIM_SETVERSION, &data_);
    return true;
}

bool TrayIcon::Restore() {
    if (!ownerWnd_ || !lastIcon_) return false;
    added_ = false;
    return Add(ownerWnd_, lastIcon_, lastTooltip_);
}

bool TrayIcon::SetIcon(HICON icon) {
    if (!added_) return false;
    if (icon == lastIcon_) return true;

    NOTIFYICONDATAW mod{};
    mod.cbSize = sizeof(mod);
    mod.hWnd   = data_.hWnd;
    mod.uID    = data_.uID;
    mod.uFlags = NIF_ICON;
    mod.hIcon  = icon;

    if (Shell_NotifyIconW(NIM_MODIFY, &mod) != FALSE) {
        lastIcon_   = icon;
        data_.hIcon = icon;
        return true;
    }
    return false;
}

bool TrayIcon::SetTooltip(const std::wstring& tooltip) {
    if (!added_) return false;
    if (tooltip == lastTooltip_) return true;

    NOTIFYICONDATAW mod{};
    mod.cbSize = sizeof(mod);
    mod.hWnd   = data_.hWnd;
    mod.uID    = data_.uID;
    mod.uFlags = NIF_TIP | NIF_SHOWTIP;
    wcsncpy_s(mod.szTip, _countof(mod.szTip), tooltip.c_str(), _TRUNCATE);

    if (Shell_NotifyIconW(NIM_MODIFY, &mod) != FALSE) {
        lastTooltip_ = tooltip;
        wcsncpy_s(data_.szTip, _countof(data_.szTip), tooltip.c_str(), _TRUNCATE);
        return true;
    }
    return false;
}

bool TrayIcon::ShowBalloon(const std::wstring& title, const std::wstring& body) {
    if (!added_) return false;

    NOTIFYICONDATAW mod{};
    mod.cbSize      = sizeof(mod);
    mod.hWnd        = data_.hWnd;
    mod.uID         = data_.uID;
    mod.uFlags      = NIF_INFO;
    mod.dwInfoFlags = NIIF_INFO | NIIF_RESPECT_QUIET_TIME;
    wcsncpy_s(mod.szInfoTitle, _countof(mod.szInfoTitle), title.c_str(), _TRUNCATE);
    wcsncpy_s(mod.szInfo,      _countof(mod.szInfo),      body.c_str(),  _TRUNCATE);
    return Shell_NotifyIconW(NIM_MODIFY, &mod) != FALSE;
}

void TrayIcon::Remove() {
    if (!added_) return;
    NOTIFYICONDATAW del{};
    del.cbSize = sizeof(del);
    del.hWnd   = data_.hWnd;
    del.uID    = data_.uID;
    Shell_NotifyIconW(NIM_DELETE, &del);
    added_ = false;
}

void TrayIcon::ShowContextMenu(HWND ownerWnd) {
    POINT pt{};
    GetCursorPos(&pt);

    HMENU menu = CreatePopupMenu();
    if (!menu) return;

    AppendMenuW(menu, MF_STRING, IDM_TRAY_SHOW,     L"Show");
    AppendMenuW(menu, MF_STRING, IDM_TRAY_SETTINGS, L"Settings...");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, IDM_TRAY_ABOUT,    L"About Spindlr");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, IDM_TRAY_EXIT,     L"Exit");
    SetMenuDefaultItem(menu, IDM_TRAY_SHOW, FALSE);

    // Required so the menu dismisses cleanly when clicking elsewhere.
    SetForegroundWindow(ownerWnd);

    TrackPopupMenuEx(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN,
                     pt.x, pt.y, ownerWnd, nullptr);
    PostMessageW(ownerWnd, WM_NULL, 0, 0);

    DestroyMenu(menu);
}

} // namespace spindlr
