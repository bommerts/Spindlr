#include "SettingsDialog.h"

#include "Config.h"
#include "DarkMode.h"
#include "ResourceIds.h"

#include <commctrl.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <string>
#include <vector>

namespace spindlr {

namespace {

constexpr wchar_t kClassName[] = L"SpindlrSettings";

// Track active dialog instance to prevent re-entrant nested Settings dialogs.
HWND g_activeDialog = nullptr;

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

// Layout constants (96 DPI logical pixels; scaled by window DPI at WM_CREATE).
constexpr int kClientW       = 480;
constexpr int kMargin        = 14;
constexpr int kSectionGap    = 10;
constexpr int kHeaderH       = 18;
constexpr int kAfterHeader   = 6;
constexpr int kRowH          = 22;
constexpr int kComboH        = 26;
constexpr int kRowToDescGap  = 4;
constexpr int kAfterDescGap  = 10;
constexpr int kIndent        = 8;
constexpr int kLabelW        = 240;
constexpr int kEditW         = 110;
constexpr int kComboW        = 180;
constexpr int kButtonW       = 90;
constexpr int kButtonH       = 30;
constexpr int kButtonAreaPad = 14;
constexpr int kBottomMargin  = 14;

struct DialogState {
    Config*  config         = nullptr;
    Settings working;
    HFONT    font           = nullptr;
    HFONT    fontBold       = nullptr;
    HFONT    fontDesc       = nullptr;
    HWND     hwndOwner      = nullptr;
    UINT     dpi            = 96;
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

    std::vector<HWND> descStatics;
    std::vector<HWND> headerStatics;
    std::vector<HWND> editControls;
    std::vector<HWND> checkboxes;

    std::function<void(Theme)>* themeChangeCb = nullptr;

    int Scale(int px) const {
        return MulDiv(px, static_cast<int>(dpi), 96);
    }
};

// ---- Owner-draw checkbox state ----
// BS_OWNERDRAW doesn't manage check state internally, so we store it in
// GWLP_USERDATA and toggle on BN_CLICKED. Classic CC v6 BS_AUTOCHECKBOX paints
// its label via UxTheme and ignores WM_CTLCOLORBTN in dark mode.

bool GetCheckBox(HWND h) {
    return GetWindowLongPtrW(h, GWLP_USERDATA) != 0;
}

void SetCheckBox(HWND h, bool checked) {
    SetWindowLongPtrW(h, GWLP_USERDATA, checked ? 1 : 0);
    InvalidateRect(h, nullptr, FALSE);
}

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
    wchar_t* end = nullptr;
    double val = wcstod(buf, &end);
    if (end == buf || !std::isfinite(val)) return fallback;
    return val;
}

int GetEditInt(HWND hEdit, int fallback) {
    wchar_t buf[32];
    if (GetWindowTextW(hEdit, buf, _countof(buf)) == 0) return fallback;
    wchar_t* end = nullptr;
    long val = wcstol(buf, &end, 10);
    if (end == buf) return fallback;
    return static_cast<int>(val);
}

void UpdateDependentEnabled(const DialogState& s) {
    const BOOL flashOn  = GetCheckBox(s.hFlashEnable)  ? TRUE : FALSE;
    const BOOL notifyOn = GetCheckBox(s.hNotifyEnable) ? TRUE : FALSE;
    EnableWindow(s.hFlashThreshold,  flashOn);
    EnableWindow(s.hNotifyThreshold, notifyOn);
    EnableWindow(s.hNotifyDuration,  notifyOn);
    EnableWindow(s.hNotifyCooldown,  notifyOn);
}

void PopulateFromWorking(DialogState& s) {
    SetCheckBox(s.hFlashEnable,     s.working.flashEnabled);
    SetEditDouble(s.hFlashThreshold,  s.working.flashThresholdBps  / (1024.0 * 1024.0));
    SetCheckBox(s.hNotifyEnable,    s.working.notifyEnabled);
    SetEditDouble(s.hNotifyThreshold, s.working.notifyThresholdBps / (1024.0 * 1024.0));
    SetEditInt   (s.hNotifyDuration,  s.working.notifyDurationSec);
    SetEditInt   (s.hNotifyCooldown,  s.working.notifyCooldownSec);
    SetCheckBox(s.hAutostart,       s.working.autostart);
    SendMessageW(s.hTheme, CB_SETCURSEL,
                 static_cast<WPARAM>(static_cast<int>(s.working.theme)), 0);
    UpdateDependentEnabled(s);
}

void PullToWorking(DialogState& s) {
    s.working.flashEnabled       = GetCheckBox(s.hFlashEnable);
    s.working.flashThresholdBps  = GetEditDouble(s.hFlashThreshold,  s.working.flashThresholdBps / (1024.0 * 1024.0)) * 1024.0 * 1024.0;

    s.working.notifyEnabled      = GetCheckBox(s.hNotifyEnable);
    s.working.notifyThresholdBps = GetEditDouble(s.hNotifyThreshold, s.working.notifyThresholdBps / (1024.0 * 1024.0)) * 1024.0 * 1024.0;

    s.working.notifyDurationSec  = GetEditInt(s.hNotifyDuration, s.working.notifyDurationSec);
    s.working.notifyCooldownSec  = GetEditInt(s.hNotifyCooldown, s.working.notifyCooldownSec);
    s.working.autostart          = GetCheckBox(s.hAutostart);

    int themeIdx = static_cast<int>(SendMessageW(s.hTheme, CB_GETCURSEL, 0, 0));
    if (themeIdx < 0 || themeIdx > static_cast<int>(Theme::Dark)) {
        themeIdx = static_cast<int>(Theme::System);
    }
    s.working.theme = static_cast<Theme>(themeIdx);

    ClampSettings(s.working);
}

// ---- Fonts & control factories ----

HFONT CreateUiFont(int pointSize, bool bold, UINT dpi) {
    LOGFONTW lf{};
    lf.lfHeight  = -MulDiv(pointSize, static_cast<int>(dpi), 72);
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
                               WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                               x, y, w, h, parent,
                               reinterpret_cast<HMENU>(static_cast<UINT_PTR>(id)),
                               nullptr, nullptr);
    SendMessageW(ctl, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    return ctl;
}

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

HWND MakeCombo(HWND parent, int id, int x, int y, int w, int dropH, HFONT font,
               std::initializer_list<const wchar_t*> items) {
    HWND ctl = CreateWindowExW(0, WC_COMBOBOXW, L"",
                               WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL |
                               CBS_DROPDOWNLIST | CBS_HASSTRINGS,
                               x, y, w, dropH, parent,
                               reinterpret_cast<HMENU>(static_cast<UINT_PTR>(id)),
                               nullptr, nullptr);
    SendMessageW(ctl, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    for (auto* it : items) {
        SendMessageW(ctl, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(it));
    }
    return ctl;
}

int MeasureWrappedHeight(HWND parent, HFONT font, const wchar_t* text, int width) {
    HDC hdc = GetDC(parent);
    HFONT old = static_cast<HFONT>(SelectObject(hdc, font));
    RECT meas{ 0, 0, width, 0 };
    DrawTextW(hdc, text, -1, &meas, DT_CALCRECT | DT_WORDBREAK | DT_LEFT | DT_NOPREFIX);
    SelectObject(hdc, old);
    ReleaseDC(parent, hdc);
    return meas.bottom - meas.top;
}

// ---- DPI-aware row builder ----

struct RowBuilder {
    DialogState* s;
    HWND parent;
    int  y;
    HFONT font;
    HFONT fontBold;
    HFONT fontDesc;

    int S(int v) const { return s->Scale(v); }

    void Header(const wchar_t* text) {
        const int margin  = S(kMargin);
        const int clientW = S(kClientW);
        const int hdrH    = S(kHeaderH);
        HWND h = MakeStatic(parent, text, margin, y,
                            clientW - 2 * margin, hdrH, fontBold);
        s->headerStatics.push_back(h);
        y += hdrH + S(kAfterHeader);
    }

    void SectionGap() { y += S(kSectionGap); }

    void Description(const wchar_t* text, int x, int width) {
        const int h = MeasureWrappedHeight(parent, fontDesc, text, width);
        HWND ctl = CreateWindowExW(0, L"STATIC", text,
            WS_CHILD | WS_VISIBLE | SS_LEFT,
            x, y, width, h, parent, nullptr, nullptr, nullptr);
        SendMessageW(ctl, WM_SETFONT, reinterpret_cast<WPARAM>(fontDesc), TRUE);
        s->descStatics.push_back(ctl);
        y += h + S(kAfterDescGap);
    }

    HWND Checkbox(int id, const wchar_t* text, const wchar_t* desc) {
        const int margin  = S(kMargin);
        const int indent  = S(kIndent);
        const int clientW = S(kClientW);
        const int rowH    = S(kRowH);
        HWND ctl = MakeCheck(parent, id, text,
            margin + indent, y,
            clientW - 2 * margin - indent, rowH, font);
        s->checkboxes.push_back(ctl);
        y += rowH + S(kRowToDescGap);
        const int dx = margin + indent + S(22);
        Description(desc, dx, clientW - margin - dx);
        return ctl;
    }

    HWND LabeledEdit(int id, const wchar_t* label, const wchar_t* desc) {
        const int margin  = S(kMargin);
        const int indent  = S(kIndent);
        const int clientW = S(kClientW);
        const int labelW  = S(kLabelW);
        const int editW   = S(kEditW);
        const int rowH    = S(kRowH);
        MakeStatic(parent, label,
            margin + indent, y + S(4), labelW, rowH - S(4), font);
        HWND ctl = MakeEdit(parent, id,
            margin + indent + labelW, y, editW, rowH, font);
        s->editControls.push_back(ctl);
        y += rowH + S(kRowToDescGap);
        const int dx = margin + indent;
        Description(desc, dx, clientW - margin - dx);
        return ctl;
    }

    HWND LabeledCombo(int id, const wchar_t* label, const wchar_t* desc,
                      std::initializer_list<const wchar_t*> items) {
        const int margin  = S(kMargin);
        const int indent  = S(kIndent);
        const int clientW = S(kClientW);
        const int labelW  = S(kLabelW);
        const int comboW  = S(kComboW);
        const int comboH  = S(kComboH);
        MakeStatic(parent, label,
            margin + indent, y + S(5), labelW, comboH - S(4), font);
        HWND ctl = MakeCombo(parent, id,
            margin + indent + labelW, y, comboW, S(200), font, items);
        y += comboH + S(kRowToDescGap);
        const int dx = margin + indent;
        Description(desc, dx, clientW - margin - dx);
        return ctl;
    }
};

// ---- Painting helpers ----

LRESULT HandleCtlColorStatic(DialogState& s, HDC hdc, HWND hctl) {
    const ThemeBrushes& br = GetThemeBrushes(s.dark);

    // Disabled EDIT controls send WM_CTLCOLORSTATIC; tint them like dimmed edits.
    const bool isEdit = std::find(s.editControls.begin(), s.editControls.end(), hctl)
                        != s.editControls.end();
    if (isEdit) {
        SetBkColor(hdc, br.ctlBgColor);
        SetTextColor(hdc, br.subFg);
        return reinterpret_cast<LRESULT>(br.ctlBg);
    }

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

    HGDIOBJ oldBrush = SelectObject(dis->hDC, GetStockObject(DC_BRUSH));
    SetDCBrushColor(dis->hDC, faceColor);
    FillRect(dis->hDC, &dis->rcItem, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));

    const COLORREF borderColor = (isDefault || hasFocus) ? br.accent : br.border;
    HPEN pen = CreatePen(PS_SOLID, isDefault ? (std::max)(1, s.Scale(2)) : 1, borderColor);
    HGDIOBJ oldPen = SelectObject(dis->hDC, pen);
    SelectObject(dis->hDC, GetStockObject(NULL_BRUSH));
    Rectangle(dis->hDC,
              dis->rcItem.left, dis->rcItem.top,
              dis->rcItem.right, dis->rcItem.bottom);
    SelectObject(dis->hDC, oldPen);
    SelectObject(dis->hDC, oldBrush);
    DeleteObject(pen);

    wchar_t text[64]{};
    GetWindowTextW(dis->hwndItem, text, _countof(text));
    SetBkMode(dis->hDC, TRANSPARENT);
    SetTextColor(dis->hDC, disabled ? br.subFg : br.fg);
    HGDIOBJ oldFont = SelectObject(dis->hDC, s.font);
    DrawTextW(dis->hDC, text, -1, &dis->rcItem,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dis->hDC, oldFont);

    if (hasFocus) {
        RECT focusRc = dis->rcItem;
        InflateRect(&focusRc, -s.Scale(3), -s.Scale(3));
        DrawFocusRect(dis->hDC, &focusRc);
    }
}

bool IsCheckboxId(int id) {
    return id == IDC_FLASH_ENABLE ||
           id == IDC_NOTIFY_ENABLE ||
           id == IDC_AUTOSTART;
}

void DrawOwnerCheckbox(DialogState& s, DRAWITEMSTRUCT* dis) {
    const ThemeBrushes& br = GetThemeBrushes(s.dark);
    const bool checked  = GetCheckBox(dis->hwndItem);
    const bool hasFocus = (dis->itemState & ODS_FOCUS)    != 0;
    const bool disabled = (dis->itemState & ODS_DISABLED) != 0;
    const bool isHot    = (dis->itemState & ODS_HOTLIGHT) != 0;

    // Reuse cached ThemeBrushes directly (zero GDI brush allocations).
    FillRect(dis->hDC, &dis->rcItem, br.bg);

    const int boxSz = s.Scale(14);
    RECT box;
    box.left   = dis->rcItem.left;
    box.top    = (dis->rcItem.top + dis->rcItem.bottom - boxSz) / 2;
    box.right  = box.left + boxSz;
    box.bottom = box.top  + boxSz;

    FillRect(dis->hDC, &box, br.ctlBg);

    const COLORREF boxBorderColor = (isHot || hasFocus) ? br.accent : br.border;
    HGDIOBJ oldPen   = SelectObject(dis->hDC, GetStockObject(DC_PEN));
    HGDIOBJ oldBrush = SelectObject(dis->hDC, GetStockObject(NULL_BRUSH));
    SetDCPenColor(dis->hDC, boxBorderColor);
    Rectangle(dis->hDC, box.left, box.top, box.right, box.bottom);
    SelectObject(dis->hDC, oldPen);
    SelectObject(dis->hDC, oldBrush);

    if (checked) {
        HPEN checkPen = CreatePen(PS_SOLID, (std::max)(1, s.Scale(2)), br.accent);
        HGDIOBJ op = SelectObject(dis->hDC, checkPen);
        POINT pts[3] = {
            { box.left + s.Scale(3),             box.top + boxSz / 2      },
            { box.left + boxSz / 2 - s.Scale(1), box.bottom - s.Scale(4)  },
            { box.right - s.Scale(3),            box.top + s.Scale(3)     },
        };
        Polyline(dis->hDC, pts, 3);
        SelectObject(dis->hDC, op);
        DeleteObject(checkPen);
    }

    RECT textRc = dis->rcItem;
    textRc.left = box.right + s.Scale(6);
    SetBkMode(dis->hDC, TRANSPARENT);
    SetTextColor(dis->hDC, disabled ? br.subFg : br.fg);
    HGDIOBJ oldFont = SelectObject(dis->hDC, s.font);
    wchar_t text[256]{};
    GetWindowTextW(dis->hwndItem, text, _countof(text));
    DrawTextW(dis->hDC, text, -1, &textRc,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    if (hasFocus) {
        RECT focusRc{ 0, 0, 0, 0 };
        DrawTextW(dis->hDC, text, -1, &focusRc,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_CALCRECT);
        const int textW = focusRc.right;
        focusRc.left   = textRc.left - 1;
        focusRc.right  = focusRc.left + textW + 2;
        focusRc.top    = dis->rcItem.top;
        focusRc.bottom = dis->rcItem.bottom;
        DrawFocusRect(dis->hDC, &focusRc);
    }
    SelectObject(dis->hDC, oldFont);
}

void ApplyThemeToControls(DialogState& s) {
    ApplyDarkExplorerTheme(s.hTheme, s.dark);
    for (HWND e : s.editControls) {
        ApplyDarkExplorerTheme(e, s.dark);
    }
}

void RefreshThemeLive(HWND hwnd, DialogState& s) {
    const bool newDark = ResolveDark(s.working.theme);
    if (newDark == s.dark) return;
    s.dark = newDark;
    EnableDarkTitleBar(hwnd, s.dark);
    ApplyThemeToControls(s);
    InvalidateRect(hwnd, nullptr, TRUE);
    RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_ERASE);
}

LRESULT CALLBACK SettingsWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    DialogState* s = reinterpret_cast<DialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    switch (msg) {
    case WM_CREATE: {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        s = reinterpret_cast<DialogState*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(s));

        UINT dpi = GetDpiForWindow(hwnd);
        s->dpi      = dpi ? dpi : 96;
        s->font     = CreateUiFont(9,  false, s->dpi);
        s->fontBold = CreateUiFont(10, true,  s->dpi);
        s->fontDesc = CreateUiFont(8,  false, s->dpi);
        s->dark     = ResolveDark(s->working.theme);

        RowBuilder b{ s, hwnd, s->Scale(kMargin), s->font, s->fontBold, s->fontDesc };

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

        const int clientW  = s->Scale(kClientW);
        const int margin   = s->Scale(kMargin);
        const int btnW     = s->Scale(kButtonW);
        const int btnH     = s->Scale(kButtonH);
        const int btnGap   = s->Scale(8);
        const int by       = b.y + s->Scale(kButtonAreaPad);

        s->hOk     = MakeButton(hwnd, IDC_OK,     L"OK",
            clientW - margin - 2 * btnW - btnGap, by, btnW, btnH, s->font);
        s->hCancel = MakeButton(hwnd, IDC_CANCEL, L"Cancel",
            clientW - margin - btnW,              by, btnW, btnH, s->font);

        PopulateFromWorking(*s);
        ApplyThemeToControls(*s);

        // Size the window cleanly around the DPI-scaled client area and center
        // on the monitor where the user's cursor / owner resides.
        const int desiredClientH = by + btnH + s->Scale(kBottomMargin);
        RECT outer{ 0, 0, clientW, desiredClientH };
        const DWORD style   = static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_STYLE));
        const DWORD exStyle = static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_EXSTYLE));
        AdjustWindowRectExForDpi(&outer, style, FALSE, exStyle, s->dpi);
        const int winW = outer.right  - outer.left;
        const int winH = outer.bottom - outer.top;

        POINT pt{};
        GetCursorPos(&pt);
        HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{ sizeof(mi) };
        GetMonitorInfoW(mon, &mi);
        const int wx = (mi.rcWork.left + mi.rcWork.right  - winW) / 2;
        const int wy = (mi.rcWork.top  + mi.rcWork.bottom - winH) / 2;
        SetWindowPos(hwnd, nullptr, wx, wy, winW, winH,
                     SWP_NOZORDER | SWP_NOACTIVATE);

        EnableDarkTitleBar(hwnd, s->dark);
        return 0;
    }

    case WM_SETTINGCHANGE:
        if (s && s->working.theme == Theme::System &&
            lParam && _wcsicmp(reinterpret_cast<const wchar_t*>(lParam), L"ImmersiveColorSet") == 0) {
            RefreshThemeLive(hwnd, *s);
        }
        return 0;

    case WM_ERASEBKGND: {
        if (!s) break;
        HDC hdc = reinterpret_cast<HDC>(wParam);
        RECT rc{};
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
            if (IsCheckboxId(static_cast<int>(dis->CtlID))) {
                DrawOwnerCheckbox(*s, dis);
            } else {
                DrawOwnerButton(*s, dis);
            }
            return TRUE;
        }
        return 0;
    }

    case WM_COMMAND: {
        if (!s) break;
        const int  id   = LOWORD(wParam);
        const WORD code = HIWORD(wParam);

        if (code == CBN_SELCHANGE && id == IDC_THEME) {
            int idx = static_cast<int>(SendMessageW(s->hTheme, CB_GETCURSEL, 0, 0));
            if (idx >= 0 && idx <= static_cast<int>(Theme::Dark)) {
                const Theme t = static_cast<Theme>(idx);
                s->working.theme = t;
                RefreshThemeLive(hwnd, *s);
                if (s->themeChangeCb && *s->themeChangeCb) {
                    (*s->themeChangeCb)(t);
                }
            }
            return 0;
        }

        if (code == BN_CLICKED && IsCheckboxId(id)) {
            HWND h = GetDlgItem(hwnd, id);
            if (h) {
                SetCheckBox(h, !GetCheckBox(h));
                UpdateDependentEnabled(*s);
            }
            return 0;
        }

        switch (id) {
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
    }

    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        if (g_activeDialog == hwnd) g_activeDialog = nullptr;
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
    wc.hIcon         = LoadIconW(hInstance, MAKEINTRESOURCEW(IDI_APP_ICON));
    wc.hIconSm       = static_cast<HICON>(LoadImageW(
        hInstance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
    wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kClassName;
    RegisterClassExW(&wc);
    registered = true;
}

} // namespace

SettingsDialog::SettingsDialog(Config& config) : config_(config) {}

void SettingsDialog::SetThemeChangeCallback(std::function<void(Theme)> cb) {
    themeChangeCb_ = std::move(cb);
}

INT_PTR SettingsDialog::Show(HWND parent, HINSTANCE hInstance) {
    // Prevent opening a second nested Settings dialog from the tray menu.
    if (g_activeDialog && IsWindow(g_activeDialog)) {
        SetForegroundWindow(g_activeDialog);
        return 0;
    }

    EnsureClassRegistered(hInstance);

    DialogState state;
    state.config        = &config_;
    state.working       = config_.Get();
    state.hwndOwner     = parent;
    state.themeChangeCb = &themeChangeCb_;

    const DWORD style   = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;
    const DWORD exStyle = WS_EX_DLGMODALFRAME | WS_EX_TOPMOST;

    HWND hwnd = CreateWindowExW(
        exStyle,
        kClassName, L"Spindlr Settings",
        style,
        CW_USEDEFAULT, CW_USEDEFAULT, kClientW, 200,
        parent, nullptr, hInstance, &state);
    if (!hwnd) return 0;

    g_activeDialog = hwnd;
    if (parent) EnableWindow(parent, FALSE);
    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);

    MSG m{};
    while (!state.done) {
        const BOOL gm = GetMessageW(&m, nullptr, 0, 0);
        if (gm == 0) {
            // Re-post WM_QUIT so the main loop terminates cleanly too.
            PostQuitMessage(static_cast<int>(m.wParam));
            if (IsWindow(hwnd)) DestroyWindow(hwnd);
            break;
        }
        if (gm < 0) break;

        if (m.message == WM_KEYDOWN &&
            (m.wParam == VK_RETURN || m.wParam == VK_ESCAPE) &&
            (m.hwnd == hwnd || IsChild(hwnd, m.hwnd))) {
            // Let an open combobox dropdown handle Enter/Escape first.
            const bool comboDropped =
                state.hTheme && SendMessageW(state.hTheme, CB_GETDROPPEDSTATE, 0, 0) != 0;
            if (!comboDropped) {
                int id = IDC_CANCEL;
                if (m.wParam == VK_RETURN) {
                    id = (GetFocus() == state.hCancel) ? IDC_CANCEL : IDC_OK;
                }
                SendMessageW(hwnd, WM_COMMAND, MAKEWPARAM(id, BN_CLICKED), 0);
                continue;
            }
        }
        if (!IsDialogMessageW(hwnd, &m)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    }

    if (state.accepted) {
        const Settings& old = config_.Get();
        const bool autostartChanged = (old.autostart != state.working.autostart);
        config_.Get() = state.working;
        config_.Save();
        if (autostartChanged) {
            config_.ApplyAutostart(state.working.autostart);
        }
    }
    return state.accepted ? 1 : 0;
}

} // namespace spindlr
