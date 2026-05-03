#include "SettingsDialog.h"

#include "Config.h"

#include <commctrl.h>
#include <windowsx.h>

#include <cwchar>
#include <string>

namespace spindlr {

namespace {

constexpr wchar_t kClassName[] = L"SpindlrSettings";

// Control IDs.
enum : int {
    IDC_FLASH_ENABLE      = 100,
    IDC_FLASH_THRESHOLD   = 101,
    IDC_NOTIFY_ENABLE     = 110,
    IDC_NOTIFY_THRESHOLD  = 111,
    IDC_NOTIFY_DURATION   = 112,
    IDC_NOTIFY_COOLDOWN   = 113,
    IDC_AUTOSTART         = 120,
    IDC_OK                = 200,
    IDC_CANCEL            = 201,
};

// Layout constants (pixels at 96 DPI).
constexpr int W           = 400;
constexpr int H           = 360;
constexpr int kMargin     = 14;
constexpr int kRowH       = 26;
constexpr int kLabelW     = 220;
constexpr int kEditW      = 110;
constexpr int kButtonW    = 80;
constexpr int kButtonH    = 28;

struct DialogState {
    Config*  config         = nullptr;
    Settings working;        // editable copy
    HFONT    font           = nullptr;
    HWND     hwndOwner      = nullptr;
    bool     accepted       = false;
    bool     done           = false;  // signals modal loop to exit

    HWND hFlashEnable     = nullptr;
    HWND hFlashThreshold  = nullptr;
    HWND hNotifyEnable    = nullptr;
    HWND hNotifyThreshold = nullptr;
    HWND hNotifyDuration  = nullptr;
    HWND hNotifyCooldown  = nullptr;
    HWND hAutostart       = nullptr;
};

void SetEditDouble(HWND hEdit, double mbps) {
    wchar_t buf[64];
    swprintf_s(buf, L"%.2f", mbps);
    SetWindowTextW(hEdit, buf);
}

void SetEditInt(HWND hEdit, int v) {
    wchar_t buf[32];
    swprintf_s(buf, L"%d", v);
    SetWindowTextW(hEdit, buf);
}

double GetEditDouble(HWND hEdit, double fallback) {
    wchar_t buf[64];
    if (GetWindowTextW(hEdit, buf, _countof(buf)) == 0) return fallback;
    return _wtof(buf);
}

int GetEditInt(HWND hEdit, int fallback) {
    wchar_t buf[32];
    if (GetWindowTextW(hEdit, buf, _countof(buf)) == 0) return fallback;
    return _wtoi(buf);
}

void PopulateFromWorking(DialogState& s) {
    Button_SetCheck(s.hFlashEnable,  s.working.flashEnabled  ? BST_CHECKED : BST_UNCHECKED);
    SetEditDouble(s.hFlashThreshold, s.working.flashThresholdBps  / (1024.0 * 1024.0));
    Button_SetCheck(s.hNotifyEnable, s.working.notifyEnabled ? BST_CHECKED : BST_UNCHECKED);
    SetEditDouble(s.hNotifyThreshold, s.working.notifyThresholdBps / (1024.0 * 1024.0));
    SetEditInt   (s.hNotifyDuration, s.working.notifyDurationSec);
    SetEditInt   (s.hNotifyCooldown, s.working.notifyCooldownSec);
    Button_SetCheck(s.hAutostart,    s.working.autostart      ? BST_CHECKED : BST_UNCHECKED);
}

void PullToWorking(DialogState& s) {
    s.working.flashEnabled       = Button_GetCheck(s.hFlashEnable)  == BST_CHECKED;
    s.working.flashThresholdBps  = GetEditDouble(s.hFlashThreshold,  0.0) * 1024.0 * 1024.0;
    if (s.working.flashThresholdBps < 0) s.working.flashThresholdBps = 0;

    s.working.notifyEnabled      = Button_GetCheck(s.hNotifyEnable) == BST_CHECKED;
    s.working.notifyThresholdBps = GetEditDouble(s.hNotifyThreshold, 100.0) * 1024.0 * 1024.0;
    if (s.working.notifyThresholdBps < 0) s.working.notifyThresholdBps = 0;

    s.working.notifyDurationSec  = GetEditInt(s.hNotifyDuration, 10);
    if (s.working.notifyDurationSec < 1)   s.working.notifyDurationSec = 1;
    if (s.working.notifyDurationSec > 600) s.working.notifyDurationSec = 600;

    s.working.notifyCooldownSec  = GetEditInt(s.hNotifyCooldown, 60);
    if (s.working.notifyCooldownSec < 0)    s.working.notifyCooldownSec = 0;
    if (s.working.notifyCooldownSec > 3600) s.working.notifyCooldownSec = 3600;

    s.working.autostart          = Button_GetCheck(s.hAutostart)    == BST_CHECKED;
}

HFONT CreateUiFont() {
    LOGFONTW lf{};
    lf.lfHeight  = -MulDiv(9, 96, 72);
    lf.lfWeight  = FW_NORMAL;
    lf.lfQuality = CLEARTYPE_QUALITY;
    wcscpy_s(lf.lfFaceName, L"Segoe UI");
    return CreateFontIndirectW(&lf);
}

HWND MakeStatic(HWND parent, const wchar_t* text, int x, int y, int w, int h, HFONT font) {
    HWND ctl = CreateWindowExW(0, L"STATIC", text,
                               WS_CHILD | WS_VISIBLE | SS_LEFT,
                               x, y, w, h, parent, nullptr, nullptr, nullptr);
    SendMessageW(ctl, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    return ctl;
}

HWND MakeEdit(HWND parent, int id, int x, int y, int w, int h, HFONT font) {
    HWND ctl = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                               WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                               x, y, w, h, parent,
                               reinterpret_cast<HMENU>(static_cast<UINT_PTR>(id)),
                               nullptr, nullptr);
    SendMessageW(ctl, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    return ctl;
}

HWND MakeCheck(HWND parent, int id, const wchar_t* text, int x, int y, int w, int h, HFONT font) {
    HWND ctl = CreateWindowExW(0, L"BUTTON", text,
                               WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                               x, y, w, h, parent,
                               reinterpret_cast<HMENU>(static_cast<UINT_PTR>(id)),
                               nullptr, nullptr);
    SendMessageW(ctl, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    return ctl;
}

HWND MakeButton(HWND parent, int id, const wchar_t* text, int x, int y, int w, int h, HFONT font, bool isDefault) {
    DWORD style = WS_CHILD | WS_VISIBLE | WS_TABSTOP | (isDefault ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON);
    HWND ctl = CreateWindowExW(0, L"BUTTON", text, style,
                               x, y, w, h, parent,
                               reinterpret_cast<HMENU>(static_cast<UINT_PTR>(id)),
                               nullptr, nullptr);
    SendMessageW(ctl, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    return ctl;
}

LRESULT CALLBACK SettingsWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    DialogState* s = reinterpret_cast<DialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    switch (msg) {
    case WM_CREATE: {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        s = reinterpret_cast<DialogState*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(s));

        s->font = CreateUiFont();
        int y = kMargin;

        // ---- Flash group ----
        MakeStatic(hwnd, L"Tray icon flash", kMargin, y, W - 2 * kMargin, 18, s->font);
        y += 22;

        s->hFlashEnable = MakeCheck(hwnd, IDC_FLASH_ENABLE,
            L"Flash tray icon when disk is busy",
            kMargin + 8, y, kLabelW + 60, 22, s->font);
        y += kRowH;

        MakeStatic(hwnd, L"  Flash threshold (MB/s, 0 = any activity):",
                   kMargin + 8, y + 4, kLabelW, 18, s->font);
        s->hFlashThreshold = MakeEdit(hwnd, IDC_FLASH_THRESHOLD,
            kMargin + 8 + kLabelW, y, kEditW, 22, s->font);
        y += kRowH + 6;

        // ---- Notification group ----
        MakeStatic(hwnd, L"Sustained-I/O notifications", kMargin, y, W - 2 * kMargin, 18, s->font);
        y += 22;

        s->hNotifyEnable = MakeCheck(hwnd, IDC_NOTIFY_ENABLE,
            L"Notify when disk is sustained-busy",
            kMargin + 8, y, kLabelW + 60, 22, s->font);
        y += kRowH;

        MakeStatic(hwnd, L"  Notify threshold (MB/s):",
                   kMargin + 8, y + 4, kLabelW, 18, s->font);
        s->hNotifyThreshold = MakeEdit(hwnd, IDC_NOTIFY_THRESHOLD,
            kMargin + 8 + kLabelW, y, kEditW, 22, s->font);
        y += kRowH;

        MakeStatic(hwnd, L"  Sustained for at least (seconds):",
                   kMargin + 8, y + 4, kLabelW, 18, s->font);
        s->hNotifyDuration = MakeEdit(hwnd, IDC_NOTIFY_DURATION,
            kMargin + 8 + kLabelW, y, kEditW, 22, s->font);
        y += kRowH;

        MakeStatic(hwnd, L"  Cooldown between notifications (seconds):",
                   kMargin + 8, y + 4, kLabelW, 18, s->font);
        s->hNotifyCooldown = MakeEdit(hwnd, IDC_NOTIFY_COOLDOWN,
            kMargin + 8 + kLabelW, y, kEditW, 22, s->font);
        y += kRowH + 6;

        // ---- General ----
        MakeStatic(hwnd, L"General", kMargin, y, W - 2 * kMargin, 18, s->font);
        y += 22;
        s->hAutostart = MakeCheck(hwnd, IDC_AUTOSTART,
            L"Start Spindlr when I sign in",
            kMargin + 8, y, kLabelW + 60, 22, s->font);
        y += kRowH;

        // ---- Buttons ----
        const int by = H - kMargin - kButtonH - 28;
        MakeButton(hwnd, IDC_OK,     L"OK",
                   W - kMargin - 2 * kButtonW - 8, by, kButtonW, kButtonH, s->font, true);
        MakeButton(hwnd, IDC_CANCEL, L"Cancel",
                   W - kMargin - kButtonW,         by, kButtonW, kButtonH, s->font, false);

        PopulateFromWorking(*s);
        return 0;
    }

    case WM_COMMAND:
        if (!s) break;
        switch (LOWORD(wParam)) {
        case IDC_OK:
            PullToWorking(*s);
            s->accepted = true;
            DestroyWindow(hwnd);
            return 0;
        case IDC_CANCEL:
            s->accepted = false;
            DestroyWindow(hwnd);
            return 0;
        }
        return 0;

    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        if (s && s->font) { DeleteObject(s->font); s->font = nullptr; }
        if (s && s->hwndOwner) {
            EnableWindow(s->hwndOwner, TRUE);
            SetForegroundWindow(s->hwndOwner);
        }
        if (s) s->done = true;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void EnsureClassRegistered(HINSTANCE hInstance) {
    static bool registered = false;
    if (registered) return;
    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = SettingsWndProc;
    wc.hInstance     = hInstance;
    wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = kClassName;
    RegisterClassExW(&wc);
    registered = true;
}

} // namespace

SettingsDialog::SettingsDialog(Config& config) : config_(config) {}

INT_PTR SettingsDialog::Show(HWND parent, HINSTANCE hInstance) {
    EnsureClassRegistered(hInstance);

    DialogState state;
    state.config    = &config_;
    state.working   = config_.Get();
    state.hwndOwner = parent;

    // Center on the parent's monitor.
    HMONITOR mon = MonitorFromWindow(parent ? parent : GetDesktopWindow(),
                                     MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{ sizeof(mi) };
    GetMonitorInfoW(mon, &mi);
    const int x = (mi.rcWork.left + mi.rcWork.right  - W) / 2;
    const int y = (mi.rcWork.top  + mi.rcWork.bottom - H) / 2;

    HWND hwnd = CreateWindowExW(
        WS_EX_DLGMODALFRAME | WS_EX_TOPMOST,
        kClassName, L"Spindlr Settings",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
        x, y, W, H,
        parent, nullptr, hInstance, &state);
    if (!hwnd) return 0;

    if (parent) EnableWindow(parent, FALSE);
    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);

    // Local modal-ish loop. Exits when the window's WM_DESTROY handler
    // sets state.done. We must NOT use PostQuitMessage here; that would
    // terminate the application's main message loop too.
    MSG m{};
    while (!state.done && GetMessageW(&m, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(hwnd, &m)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    }

    if (state.accepted) {
        const Settings& old = config_.Get();
        bool autostartChanged = (old.autostart != state.working.autostart);
        config_.Get() = state.working;
        config_.Save();
        if (autostartChanged) {
            config_.ApplyAutostart(state.working.autostart);
        }
    }
    return state.accepted ? 1 : 0;
}

} // namespace spindlr
