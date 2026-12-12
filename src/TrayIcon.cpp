#include "TrayIcon.h"

#include <cwchar>

namespace spindlr {

TrayIcon::~TrayIcon() {
    Remove();
}

bool TrayIcon::Add(HWND ownerWnd, HICON icon, const std::wstring& tooltip) {
    data_                  = {};
    data_.cbSize           = sizeof(NOTIFYICONDATAW);
    data_.hWnd             = ownerWnd;
    data_.uID              = 1;
    data_.uFlags           = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP;
    data_.uCallbackMessage = WM_SPINDLR_TRAY;
    data_.hIcon            = icon;
    data_.uVersion         = NOTIFYICON_VERSION_4;
    wcsncpy_s(data_.szTip, _countof(data_.szTip), tooltip.c_str(), _TRUNCATE);

    return Restore();
}

bool TrayIcon::Restore() {
    // Explorer may be starting or may still own the previous registration.
    added_ = (notify_(NIM_ADD, &data_) || notify_(NIM_MODIFY, &data_)) &&
             notify_(NIM_SETVERSION, &data_);
    if (!added_) retryAfter_ = GetTickCount64() + 3000;
    return added_;
}

void TrayIcon::RetryIfMissing(ULONGLONG now) {
    if (!added_ && data_.hWnd && now >= retryAfter_) Restore();
}

bool TrayIcon::SetIcon(HICON icon) {
    if (icon == data_.hIcon) return added_;
    data_.hIcon = icon;
    if (added_) {
        NOTIFYICONDATAW mod = data_;
        mod.uFlags = NIF_ICON;
        added_ = notify_(NIM_MODIFY, &mod) != FALSE;
    }
    return added_;
}

bool TrayIcon::SetTooltip(const std::wstring& tooltip) {
    if (tooltip == data_.szTip) return added_;
    wcsncpy_s(data_.szTip, _countof(data_.szTip), tooltip.c_str(), _TRUNCATE);
    if (added_) {
        NOTIFYICONDATAW mod = data_;
        mod.uFlags = NIF_TIP | NIF_SHOWTIP;
        added_ = notify_(NIM_MODIFY, &mod) != FALSE;
    }
    return added_;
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
    return notify_(NIM_MODIFY, &mod) != FALSE;
}

void TrayIcon::Remove() {
    if (!data_.hWnd) return;
    NOTIFYICONDATAW del{};
    del.cbSize = sizeof(del);
    del.hWnd   = data_.hWnd;
    del.uID    = data_.uID;
    notify_(NIM_DELETE, &del);
    data_.hWnd = nullptr;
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
