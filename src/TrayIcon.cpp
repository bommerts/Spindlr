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
    data_.hWnd             = ownerWnd;
    data_.uID              = 1;
    data_.uFlags           = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP;
    data_.uCallbackMessage = WM_SPINDLR_TRAY;
    data_.hIcon            = icon;
    data_.uVersion         = NOTIFYICON_VERSION_4;

    const wchar_t* tip = tooltip.c_str();
    wcsncpy_s(data_.szTip, _countof(data_.szTip), tip, _TRUNCATE);

    if (!Shell_NotifyIconW(NIM_ADD, &data_)) {
        return false;
    }
    added_ = true;

    // Opt into NOTIFYICON_VERSION_4 semantics (modern click handling).
    Shell_NotifyIconW(NIM_SETVERSION, &data_);
    return true;
}

bool TrayIcon::SetIcon(HICON icon) {
    if (!added_) return false;
    data_.uFlags = NIF_ICON;
    data_.hIcon  = icon;
    return Shell_NotifyIconW(NIM_MODIFY, &data_) != FALSE;
}

bool TrayIcon::SetTooltip(const std::wstring& tooltip) {
    if (!added_) return false;
    data_.uFlags = NIF_TIP | NIF_SHOWTIP;
    wcsncpy_s(data_.szTip, _countof(data_.szTip), tooltip.c_str(), _TRUNCATE);
    return Shell_NotifyIconW(NIM_MODIFY, &data_) != FALSE;
}

bool TrayIcon::ShowBalloon(const std::wstring& title, const std::wstring& body) {
    if (!added_) return false;
    data_.uFlags     = NIF_INFO;
    data_.dwInfoFlags = NIIF_INFO | NIIF_RESPECT_QUIET_TIME;
    wcsncpy_s(data_.szInfoTitle, _countof(data_.szInfoTitle), title.c_str(), _TRUNCATE);
    wcsncpy_s(data_.szInfo,      _countof(data_.szInfo),      body.c_str(),  _TRUNCATE);
    return Shell_NotifyIconW(NIM_MODIFY, &data_) != FALSE;
}

void TrayIcon::Remove() {
    if (!added_) return;
    Shell_NotifyIconW(NIM_DELETE, &data_);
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

    // Required so the menu dismisses correctly when clicking elsewhere.
    SetForegroundWindow(ownerWnd);

    TrackPopupMenuEx(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN,
                     pt.x, pt.y, ownerWnd, nullptr);

    DestroyMenu(menu);
}

} // namespace spindlr
