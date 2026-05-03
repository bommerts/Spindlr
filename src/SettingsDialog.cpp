#include "SettingsDialog.h"

#include "Config.h"
#include "DarkMode.h"

#include <commctrl.h>
#include <windowsx.h>

#include <algorithm>
#include <cwchar>
#include <string>
#include <vector>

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
    IDC_THEME             = 121,
    IDC_OK                = 200,
    IDC_CANCEL            = 201,
};

// Layout constants (96 DPI logical pixels). Treated as the desired *client*
// size; AdjustWindowRectExForDpi computes the outer window size when we
// create the dialog, so the title bar and frame no longer eat into the
// usable area (which is what was clipping the OK/Cancel row).
constexpr int kClientW       = 480;
constexpr int kClientH       = 620;
constexpr int kMargin        = 14;
constexpr int kSectionGap    = 10;
constexpr int kHeaderH       = 18;
constexpr int kAfterHeader   = 6;
constexpr int kRowH          = 22;
constexpr int kComboH        = 26;
constexpr int kDescH         = 18;
constexpr int kRowToDescGap  = 4;
constexpr int kAfterDescGap  = 10;
constexpr int kIndent        = 8;
constexpr int kLabelW        = 240;
constexpr int kEditW         = 110;
constexpr int kComboW        = 180;
constexpr int kButtonW       = 90;
constexpr int kButtonH       = 30;

struct DialogState {
    Config*  config         = nullptr;
    Settings working;
    HFONT    font           = nullptr;
    HFONT    fontBold       = nullptr;
    HFONT    fontDesc       = nullptr;
    HWND     hwndOwner      = nullptr;
    bool     accepted       = false;
    bool     done           = false;
    bool     dark           = false;

    HWND hFlashEnable     = nullptr;
    HWND hFlashThreshold  = nullptr;
    HWND hNotifyEnable    = nullptr;
    HWND hNotifyThreshold = nullptr;
    HWND hNotifyDuration  = nullptr;
    HWND hNotifyCooldown  = nullptr;
    HWND hAutostart       = nullptr;
    HWND hTheme           = nullptr;
    HWND hOk              = nullptr;
    HWND hCancel          = nullptr;

    // Tracked so WM_CTLCOLORSTATIC can colour them differently:
    //   - description statics use the muted "subtle" foreground
    //   - section headers stay on the primary foreground but bold
    std::vector<HWND> descStatics;
    std::vector<HWND> headerStatics;
    std::vector<HWND> editControls;
};

// ---- Field marshaling ----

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
    SendMessageW(s.hTheme, CB_SETCURSEL,
                 static_cast<WPARAM>(static_cast<int>(s.working.theme)), 0);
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

    int themeIdx = static_cast<int>(SendMessageW(s.hTheme, CB_GETCURSEL, 0, 0));
    if (themeIdx < 0 || themeIdx > static_cast<int>(Theme::Dark)) {
        themeIdx = static_cast<int>(Theme::System);
    }
    s.working.theme = static_cast<Theme>(themeIdx);
}

// ---- Fonts & control factories ----

HFONT CreateUiFont(int pointSize, bool bold) {
    LOGFONTW lf{};
    lf.lfHeight  = -MulDiv(pointSize, 96, 72);
    lf.lfWeight  = bold ? FW_SEMIBOLD : FW_NORMAL;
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

// Owner-drawn push button so we can paint a coherent dark/light face.
// (Common Controls v6 buttons ignore CTLCOLOR for their face, and the
//  "DarkMode_*" theme classes for buttons are undocumented.)
HWND MakeButton(HWND parent, int id, const wchar_t* text,
                int x, int y, int w, int h, HFONT font) {
    HWND ctl = CreateWindowExW(0, L"BUTTON", text,
                               WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                               x, y, w, h, parent,
                               reinterpret_cast<HMENU>(static_cast<UINT_PTR>(id)),
                               nullptr, nullptr);
    SendMessageW(ctl, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    return ctl;
}

HWND MakeCombo(HWND parent, int id, int x, int y, int w, HFONT font,
               std::initializer_list<const wchar_t*> items) {
    // Note: the height passed to a CBS_DROPDOWNLIST combobox is the *total*
    // dropdown height (closed face + drop list). 200 px gives plenty of room.
    HWND ctl = CreateWindowExW(0, WC_COMBOBOXW, L"",
                               WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL |
                               CBS_DROPDOWNLIST | CBS_HASSTRINGS,
                               x, y, w, 200, parent,
                               reinterpret_cast<HMENU>(static_cast<UINT_PTR>(id)),
                               nullptr, nullptr);
    SendMessageW(ctl, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    for (auto* it : items) {
        SendMessageW(ctl, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(it));
    }
    return ctl;
}

// ---- Row builder. Tracks a vertical cursor while emitting controls. ----

struct RowBuilder {
    DialogState* s;
    HWND parent;
    int  y;
    HFONT font;
    HFONT fontBold;
    HFONT fontDesc;

    void Header(const wchar_t* text) {
        HWND h = MakeStatic(parent, text, kMargin, y,
                            kClientW - 2 * kMargin, kHeaderH, fontBold);
        s->headerStatics.push_back(h);
        y += kHeaderH + kAfterHeader;
    }

    void SectionGap() { y += kSectionGap; }

    void Description(const wchar_t* text, int x, int width) {
        HWND h = CreateWindowExW(0, L"STATIC", text,
            WS_CHILD | WS_VISIBLE | SS_LEFT,
            x, y, width, kDescH, parent, nullptr, nullptr, nullptr);
        SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(fontDesc), TRUE);
        s->descStatics.push_back(h);
        y += kDescH + kAfterDescGap;
    }

    HWND Checkbox(int id, const wchar_t* text, const wchar_t* desc) {
        HWND ctl = MakeCheck(parent, id, text,
            kMargin + kIndent, y,
            kClientW - 2 * kMargin - kIndent, kRowH, font);
        y += kRowH + kRowToDescGap;
        // Indent the description so it lines up under the checkbox label.
        const int dx = kMargin + kIndent + 22;
        Description(desc, dx, kClientW - kMargin - dx);
        return ctl;
    }

    HWND LabeledEdit(int id, const wchar_t* label, const wchar_t* desc) {
        MakeStatic(parent, label,
            kMargin + kIndent, y + 4, kLabelW, kRowH - 4, font);
        HWND ctl = MakeEdit(parent, id,
            kMargin + kIndent + kLabelW, y, kEditW, kRowH, font);
        s->editControls.push_back(ctl);
        y += kRowH + kRowToDescGap;
        const int dx = kMargin + kIndent;
        Description(desc, dx, kClientW - kMargin - dx);
        return ctl;
    }

    HWND LabeledCombo(int id, const wchar_t* label, const wchar_t* desc,
                      std::initializer_list<const wchar_t*> items) {
        MakeStatic(parent, label,
            kMargin + kIndent, y + 5, kLabelW, kComboH - 4, font);
        HWND ctl = MakeCombo(parent, id,
            kMargin + kIndent + kLabelW, y, kComboW, font, items);
        y += kComboH + kRowToDescGap;
        const int dx = kMargin + kIndent;
        Description(desc, dx, kClientW - kMargin - dx);
        return ctl;
    }
};

// ---- Painting helpers ----

LRESULT HandleCtlColorStatic(DialogState& s, HDC hdc, HWND hctl) {
    const ThemeBrushes& br = GetThemeBrushes(s.dark);
    SetBkColor(hdc, br.bgColor);
    SetBkMode(hdc, OPAQUE);
    const bool isDesc = std::find(s.descStatics.begin(), s.descStatics.end(), hctl)
                        != s.descStatics.end();
    SetTextColor(hdc, isDesc ? br.subFg : br.fg);
    return reinterpret_cast<LRESULT>(br.bg);
}

LRESULT HandleCtlColorEdit(DialogState& s, HDC hdc) {
    const ThemeBrushes& br = GetThemeBrushes(s.dark);
    SetBkColor(hdc, br.ctlBgColor);
    SetTextColor(hdc, br.fg);
    return reinterpret_cast<LRESULT>(br.ctlBg);
}

LRESULT HandleCtlColorListBox(DialogState& s, HDC hdc) {
    const ThemeBrushes& br = GetThemeBrushes(s.dark);
    SetBkColor(hdc, br.ctlBgColor);
    SetTextColor(hdc, br.fg);
    return reinterpret_cast<LRESULT>(br.ctlBg);
}

void DrawOwnerButton(DialogState& s, DRAWITEMSTRUCT* dis) {
    const ThemeBrushes& br = GetThemeBrushes(s.dark);
    const bool isDefault = (dis->CtlID == IDC_OK);
    const bool isHot     = (dis->itemState & ODS_HOTLIGHT) != 0;
    const bool isPressed = (dis->itemState & ODS_SELECTED) != 0;
    const bool hasFocus  = (dis->itemState & ODS_FOCUS)    != 0;
    const bool disabled  = (dis->itemState & ODS_DISABLED) != 0;

    COLORREF faceColor;
    if (s.dark) {
        faceColor = isPressed ? RGB(70, 70, 70)
                  : isHot     ? RGB(60, 60, 60)
                              : RGB(50, 50, 50);
    } else {
        faceColor = isPressed ? RGB(204, 228, 247)
                  : isHot     ? RGB(229, 241, 251)
                              : RGB(225, 225, 225);
    }
    HBRUSH face = CreateSolidBrush(faceColor);
    FillRect(dis->hDC, &dis->rcItem, face);
    DeleteObject(face);

    const COLORREF borderColor =
        (isDefault || hasFocus) ? br.accent : br.border;
    HPEN pen = CreatePen(PS_SOLID, isDefault ? 2 : 1, borderColor);
    HGDIOBJ oldPen   = SelectObject(dis->hDC, pen);
    HGDIOBJ oldBrush = SelectObject(dis->hDC, GetStockObject(NULL_BRUSH));
    Rectangle(dis->hDC,
              dis->rcItem.left, dis->rcItem.top,
              dis->rcItem.right, dis->rcItem.bottom);
    SelectObject(dis->hDC, oldPen);
    SelectObject(dis->hDC, oldBrush);
    DeleteObject(pen);

    wchar_t text[64];
    text[0] = 0;
    GetWindowTextW(dis->hwndItem, text, _countof(text));
    SetBkMode(dis->hDC, TRANSPARENT);
    SetTextColor(dis->hDC, disabled ? br.subFg : br.fg);
    HGDIOBJ oldFont = SelectObject(dis->hDC, s.font);
    DrawTextW(dis->hDC, text, -1, &dis->rcItem,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dis->hDC, oldFont);

    if (hasFocus) {
        RECT focusRc = dis->rcItem;
        InflateRect(&focusRc, -3, -3);
        DrawFocusRect(dis->hDC, &focusRc);
    }
}

void ApplyThemeToControls(DialogState& s) {
    ApplyDarkExplorerTheme(s.hTheme, s.dark);
    for (HWND e : s.editControls) {
        ApplyDarkExplorerTheme(e, s.dark);
    }
}

LRESULT CALLBACK SettingsWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    DialogState* s = reinterpret_cast<DialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    switch (msg) {
    case WM_CREATE: {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        s = reinterpret_cast<DialogState*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(s));

        s->font     = CreateUiFont(9,  false);
        s->fontBold = CreateUiFont(10, true);
        s->fontDesc = CreateUiFont(8,  false);
        s->dark     = ResolveDark(s->working.theme);

        RowBuilder b{ s, hwnd, kMargin, s->font, s->fontBold, s->fontDesc };

        b.Header(L"Tray icon flash");
        s->hFlashEnable = b.Checkbox(IDC_FLASH_ENABLE,
            L"Flash tray icon when disk is busy",
            L"Lights the tray icon amber whenever any disk read/write is happening.");
        s->hFlashThreshold = b.LabeledEdit(IDC_FLASH_THRESHOLD,
            L"Flash threshold (MB/s, 0 = any activity):",
            L"Minimum system-wide I/O rate that triggers the flash. 0 flashes on any activity.");

        b.SectionGap();
        b.Header(L"Sustained-I/O notifications");
        s->hNotifyEnable = b.Checkbox(IDC_NOTIFY_ENABLE,
            L"Notify when disk is sustained-busy",
            L"Shows a Windows balloon when sustained disk I/O exceeds the threshold below.");
        s->hNotifyThreshold = b.LabeledEdit(IDC_NOTIFY_THRESHOLD,
            L"Notify threshold (MB/s):",
            L"Average I/O over the duration window that must be exceeded to fire a notification.");
        s->hNotifyDuration = b.LabeledEdit(IDC_NOTIFY_DURATION,
            L"Sustained for at least (seconds):",
            L"How long the rate must stay above the threshold before notifying. Smooths brief spikes.");
        s->hNotifyCooldown = b.LabeledEdit(IDC_NOTIFY_COOLDOWN,
            L"Cooldown between notifications (seconds):",
            L"Minimum seconds before the same notification can fire again, to prevent spam.");

        b.SectionGap();
        b.Header(L"General");
        s->hAutostart = b.Checkbox(IDC_AUTOSTART,
            L"Start Spindlr when I sign in",
            L"Adds Spindlr to your Windows startup so it launches automatically at logon.");
        s->hTheme = b.LabeledCombo(IDC_THEME,
            L"Theme:",
            L"Appearance for Spindlr's own windows. The tray icon and Windows balloons are unaffected.",
            { L"Follow system", L"Light", L"Dark" });

        // Buttons anchored to the bottom-right of the client area, with the
        // bottom margin guaranteed so they're never clipped.
        const int by = kClientH - kMargin - kButtonH;
        s->hOk     = MakeButton(hwnd, IDC_OK,     L"OK",
            kClientW - kMargin - 2 * kButtonW - 8, by, kButtonW, kButtonH, s->font);
        s->hCancel = MakeButton(hwnd, IDC_CANCEL, L"Cancel",
            kClientW - kMargin - kButtonW,         by, kButtonW, kButtonH, s->font);

        PopulateFromWorking(*s);
        ApplyThemeToControls(*s);
        return 0;
    }

    case WM_ERASEBKGND: {
        if (!s) break;
        HDC hdc = reinterpret_cast<HDC>(wParam);
        RECT rc;
        GetClientRect(hwnd, &rc);
        const ThemeBrushes& br = GetThemeBrushes(s->dark);
        FillRect(hdc, &rc, br.bg);
        return 1;
    }

    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
        if (!s) break;
        return HandleCtlColorStatic(*s,
                                    reinterpret_cast<HDC>(wParam),
                                    reinterpret_cast<HWND>(lParam));

    case WM_CTLCOLOREDIT:
        if (!s) break;
        return HandleCtlColorEdit(*s, reinterpret_cast<HDC>(wParam));

    case WM_CTLCOLORLISTBOX:
        if (!s) break;
        return HandleCtlColorListBox(*s, reinterpret_cast<HDC>(wParam));

    case WM_DRAWITEM: {
        if (!s) break;
        auto* dis = reinterpret_cast<DRAWITEMSTRUCT*>(lParam);
        if (dis && dis->CtlType == ODT_BUTTON) {
            DrawOwnerButton(*s, dis);
            return TRUE;
        }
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
        if (s) {
            if (s->font)     { DeleteObject(s->font);     s->font     = nullptr; }
            if (s->fontBold) { DeleteObject(s->fontBold); s->fontBold = nullptr; }
            if (s->fontDesc) { DeleteObject(s->fontDesc); s->fontDesc = nullptr; }
            if (s->hwndOwner) {
                EnableWindow(s->hwndOwner, TRUE);
                SetForegroundWindow(s->hwndOwner);
            }
            s->done = true;
        }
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
    // We paint our own background in WM_ERASEBKGND so we can switch palettes.
    wc.hbrBackground = nullptr;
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

    // Compute the *outer* window size from the desired client size, taking
    // the parent monitor's DPI into account. The previous code passed the
    // logical client size as the window size, so the title bar + frame ate
    // into the layout and the OK/Cancel row could be clipped.
    const DWORD style   = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;
    const DWORD exStyle = WS_EX_DLGMODALFRAME | WS_EX_TOPMOST;

    UINT dpi = 96;
    HWND dpiRef = parent ? parent : GetDesktopWindow();
    if (dpiRef) {
        UINT d = GetDpiForWindow(dpiRef);
        if (d) dpi = d;
    }
    const int clientWPx = MulDiv(kClientW, dpi, 96);
    const int clientHPx = MulDiv(kClientH, dpi, 96);
    RECT outer{ 0, 0, clientWPx, clientHPx };
    AdjustWindowRectExForDpi(&outer, style, FALSE, exStyle, dpi);
    const int winW = outer.right  - outer.left;
    const int winH = outer.bottom - outer.top;

    // Center on the parent's monitor.
    HMONITOR mon = MonitorFromWindow(dpiRef, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{ sizeof(mi) };
    GetMonitorInfoW(mon, &mi);
    const int x = (mi.rcWork.left + mi.rcWork.right  - winW) / 2;
    const int y = (mi.rcWork.top  + mi.rcWork.bottom - winH) / 2;

    HWND hwnd = CreateWindowExW(
        exStyle,
        kClassName, L"Spindlr Settings",
        style,
        x, y, winW, winH,
        parent, nullptr, hInstance, &state);
    if (!hwnd) return 0;

    // Apply the dark/light title bar based on the *current* setting; the
    // user can change the combo and click OK to take effect on next open.
    EnableDarkTitleBar(hwnd, state.dark);

    if (parent) EnableWindow(parent, FALSE);
    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);

    // Local modal-ish loop. Exits when the window's WM_DESTROY handler
    // sets state.done. We must NOT use PostQuitMessage here; that would
    // terminate the application's main message loop too.
    //
    // We also handle Enter/Escape ourselves because IDC_OK/IDC_CANCEL are
    // BS_OWNERDRAW (so BS_DEFPUSHBUTTON's "default button on Enter" semantics
    // don't apply).
    MSG m{};
    while (!state.done && GetMessageW(&m, nullptr, 0, 0) > 0) {
        if (m.message == WM_KEYDOWN &&
            (m.wParam == VK_RETURN || m.wParam == VK_ESCAPE) &&
            (m.hwnd == hwnd || IsChild(hwnd, m.hwnd))) {
            const int id = (m.wParam == VK_RETURN) ? IDC_OK : IDC_CANCEL;
            SendMessageW(hwnd, WM_COMMAND, MAKEWPARAM(id, BN_CLICKED), 0);
            continue;
        }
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
