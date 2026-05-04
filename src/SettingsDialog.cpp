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

// Layout constants (96 DPI logical pixels). The window's *client* size is
// computed from the actual measured content during WM_CREATE; only the width
// is fixed, and the height grows/shrinks to fit. AdjustWindowRectExForDpi is
// then used to derive the outer window size so the title bar + frame don't
// eat into the layout (which is what was clipping the OK/Cancel row before).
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
constexpr int kButtonAreaPad = 14; // gap between content and the button row
constexpr int kBottomMargin  = 14; // gap below the button row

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
    std::vector<HWND> checkboxes;

    // Pointer to the SettingsDialog member, set in Show(). Invoked on every
    // CBN_SELCHANGE on the theme combobox so the rest of the app can
    // live-preview the change. nullptr if no callback was registered.
    std::function<void(Theme)>* themeChangeCb = nullptr;
};

// ---- Field marshaling ----

void PopulateFromWorking(DialogState& s);
void PullToWorking(DialogState& s);

// ---- Owner-draw checkbox state (BS_OWNERDRAW doesn't manage check state
// internally, so we stash it in the control's GWLP_USERDATA word and toggle
// it ourselves on BN_CLICKED). The classic CC v6 BS_AUTOCHECKBOX paints its
// own label via UxTheme, which ignores WM_CTLCOLORBTN — that's why the
// checkbox text was rendering as black-on-dark before this rewrite. ----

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
    return _wtof(buf);
}

int GetEditInt(HWND hEdit, int fallback) {
    wchar_t buf[32];
    if (GetWindowTextW(hEdit, buf, _countof(buf)) == 0) return fallback;
    return _wtoi(buf);
}

void PopulateFromWorking(DialogState& s) {
    SetCheckBox(s.hFlashEnable,  s.working.flashEnabled);
    SetEditDouble(s.hFlashThreshold, s.working.flashThresholdBps  / (1024.0 * 1024.0));
    SetCheckBox(s.hNotifyEnable, s.working.notifyEnabled);
    SetEditDouble(s.hNotifyThreshold, s.working.notifyThresholdBps / (1024.0 * 1024.0));
    SetEditInt   (s.hNotifyDuration, s.working.notifyDurationSec);
    SetEditInt   (s.hNotifyCooldown, s.working.notifyCooldownSec);
    SetCheckBox(s.hAutostart,    s.working.autostart);
    SendMessageW(s.hTheme, CB_SETCURSEL,
                 static_cast<WPARAM>(static_cast<int>(s.working.theme)), 0);
}

void PullToWorking(DialogState& s) {
    s.working.flashEnabled       = GetCheckBox(s.hFlashEnable);
    s.working.flashThresholdBps  = GetEditDouble(s.hFlashThreshold,  0.0) * 1024.0 * 1024.0;
    if (s.working.flashThresholdBps < 0) s.working.flashThresholdBps = 0;

    s.working.notifyEnabled      = GetCheckBox(s.hNotifyEnable);
    s.working.notifyThresholdBps = GetEditDouble(s.hNotifyThreshold, 100.0) * 1024.0 * 1024.0;
    if (s.working.notifyThresholdBps < 0) s.working.notifyThresholdBps = 0;

    s.working.notifyDurationSec  = GetEditInt(s.hNotifyDuration, 10);
    if (s.working.notifyDurationSec < 1)   s.working.notifyDurationSec = 1;
    if (s.working.notifyDurationSec > 600) s.working.notifyDurationSec = 600;

    s.working.notifyCooldownSec  = GetEditInt(s.hNotifyCooldown, 60);
    if (s.working.notifyCooldownSec < 0)    s.working.notifyCooldownSec = 0;
    if (s.working.notifyCooldownSec > 3600) s.working.notifyCooldownSec = 3600;

    s.working.autostart          = GetCheckBox(s.hAutostart);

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
    // Owner-drawn so the label respects our dark/light palette. CC v6's
    // BS_AUTOCHECKBOX paints its own label via UxTheme, which ignores
    // WM_CTLCOLORBTN, so the text would otherwise stay near-black on a
    // near-black background. We track the check state ourselves in
    // GWLP_USERDATA via SetCheckBox/GetCheckBox.
    HWND ctl = CreateWindowExW(0, L"BUTTON", text,
                               WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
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

// Measure how tall a wrapped block of text would be when laid out at the
// given width with the given font. Used so description statics get exactly
// the height they need (the previous fixed 18 px was clipping every line
// past the first whenever a description wrapped).
int MeasureWrappedHeight(HWND parent, HFONT font, const wchar_t* text, int width) {
    HDC hdc = GetDC(parent);
    HFONT old = static_cast<HFONT>(SelectObject(hdc, font));
    RECT meas{ 0, 0, width, 0 };
    DrawTextW(hdc, text, -1, &meas, DT_CALCRECT | DT_WORDBREAK | DT_LEFT | DT_NOPREFIX);
    SelectObject(hdc, old);
    ReleaseDC(parent, hdc);
    return meas.bottom - meas.top;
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
        const int h = MeasureWrappedHeight(parent, fontDesc, text, width);
        HWND ctl = CreateWindowExW(0, L"STATIC", text,
            WS_CHILD | WS_VISIBLE | SS_LEFT,
            x, y, width, h, parent, nullptr, nullptr, nullptr);
        SendMessageW(ctl, WM_SETFONT, reinterpret_cast<WPARAM>(fontDesc), TRUE);
        s->descStatics.push_back(ctl);
        y += h + kAfterDescGap;
    }

    HWND Checkbox(int id, const wchar_t* text, const wchar_t* desc) {
        HWND ctl = MakeCheck(parent, id, text,
            kMargin + kIndent, y,
            kClientW - 2 * kMargin - kIndent, kRowH, font);
        s->checkboxes.push_back(ctl);
        y += kRowH + kRowToDescGap;
        // Indent the description so it lines up under the checkbox label
        // (past the box + a small gap).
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

    // Background matches the dialog so the row blends in.
    HBRUSH bg = CreateSolidBrush(br.bgColor);
    FillRect(dis->hDC, &dis->rcItem, bg);
    DeleteObject(bg);

    // 14x14 box vertically centered in the row.
    constexpr int kBox = 14;
    RECT box;
    box.left   = dis->rcItem.left;
    box.top    = (dis->rcItem.top + dis->rcItem.bottom - kBox) / 2;
    box.right  = box.left + kBox;
    box.bottom = box.top  + kBox;

    HBRUSH boxBg = CreateSolidBrush(br.ctlBgColor);
    FillRect(dis->hDC, &box, boxBg);
    DeleteObject(boxBg);

    const COLORREF boxBorderColor = (isHot || hasFocus) ? br.accent : br.border;
    HPEN borderPen = CreatePen(PS_SOLID, 1, boxBorderColor);
    HGDIOBJ oldPen   = SelectObject(dis->hDC, borderPen);
    HGDIOBJ oldBrush = SelectObject(dis->hDC, GetStockObject(NULL_BRUSH));
    Rectangle(dis->hDC, box.left, box.top, box.right, box.bottom);
    SelectObject(dis->hDC, oldPen);
    SelectObject(dis->hDC, oldBrush);
    DeleteObject(borderPen);

    if (checked) {
        HPEN checkPen = CreatePen(PS_SOLID, 2, br.accent);
        HGDIOBJ op = SelectObject(dis->hDC, checkPen);
        // Two-stroke checkmark roughly inside the box.
        POINT pts[3] = {
            { box.left + 3,           box.top + kBox / 2     },
            { box.left + kBox / 2 - 1, box.bottom - 4         },
            { box.right - 3,          box.top + 3            },
        };
        Polyline(dis->hDC, pts, 3);
        SelectObject(dis->hDC, op);
        DeleteObject(checkPen);
    }

    // Label.
    RECT textRc = dis->rcItem;
    textRc.left = box.right + 6;
    SetBkMode(dis->hDC, TRANSPARENT);
    SetTextColor(dis->hDC, disabled ? br.subFg : br.fg);
    HGDIOBJ oldFont = SelectObject(dis->hDC, s.font);
    wchar_t text[256];
    text[0] = 0;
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

        // Buttons go below the last description, with a fixed gap and a
        // bottom margin guaranteed by sizing the window to fit.
        const int contentBottom = b.y;
        const int by = contentBottom + kButtonAreaPad;
        s->hOk     = MakeButton(hwnd, IDC_OK,     L"OK",
            kClientW - kMargin - 2 * kButtonW - 8, by, kButtonW, kButtonH, s->font);
        s->hCancel = MakeButton(hwnd, IDC_CANCEL, L"Cancel",
            kClientW - kMargin - kButtonW,         by, kButtonW, kButtonH, s->font);

        PopulateFromWorking(*s);
        ApplyThemeToControls(*s);

        // Now that the actual content height is known, size the window to
        // fit it exactly. Compute the outer size from the desired client
        // size via AdjustWindowRectExForDpi (so the title bar and frame
        // are accounted for), then re-center on the parent monitor. This
        // happens before ShowWindow() in Show(), so the user never sees
        // an intermediate size.
        const int desiredClientH = by + kButtonH + kBottomMargin;
        UINT dpi = GetDpiForWindow(hwnd);
        if (!dpi) dpi = 96;
        RECT outer{ 0, 0,
                    MulDiv(kClientW,        dpi, 96),
                    MulDiv(desiredClientH,  dpi, 96) };
        const DWORD style   = static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_STYLE));
        const DWORD exStyle = static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_EXSTYLE));
        AdjustWindowRectExForDpi(&outer, style, FALSE, exStyle, dpi);
        const int winW = outer.right  - outer.left;
        const int winH = outer.bottom - outer.top;

        HWND monRef = s->hwndOwner ? s->hwndOwner : hwnd;
        HMONITOR mon = MonitorFromWindow(monRef, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{ sizeof(mi) };
        GetMonitorInfoW(mon, &mi);
        const int wx = (mi.rcWork.left + mi.rcWork.right  - winW) / 2;
        const int wy = (mi.rcWork.top  + mi.rcWork.bottom - winH) / 2;
        SetWindowPos(hwnd, nullptr, wx, wy, winW, winH,
                     SWP_NOZORDER | SWP_NOACTIVATE);

        EnableDarkTitleBar(hwnd, s->dark);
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
        const int    id   = LOWORD(wParam);
        const WORD   code = HIWORD(wParam);

        // Live theme preview: re-resolve dark/light, repaint, and notify the
        // app so it can update other surfaces (popup window) immediately.
        if (code == CBN_SELCHANGE && id == IDC_THEME) {
            int idx = static_cast<int>(SendMessageW(s->hTheme, CB_GETCURSEL, 0, 0));
            if (idx >= 0 && idx <= static_cast<int>(Theme::Dark)) {
                const Theme t = static_cast<Theme>(idx);
                s->working.theme = t;
                s->dark          = ResolveDark(t);
                EnableDarkTitleBar(hwnd, s->dark);
                ApplyThemeToControls(*s);
                InvalidateRect(hwnd, nullptr, TRUE);
                if (s->themeChangeCb && *s->themeChangeCb) {
                    (*s->themeChangeCb)(t);
                }
            }
            return 0;
        }

        // Owner-draw checkboxes don't auto-toggle; we manage their state.
        if (code == BN_CLICKED && IsCheckboxId(id)) {
            HWND h = GetDlgItem(hwnd, id);
            if (h) SetCheckBox(h, !GetCheckBox(h));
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

void SettingsDialog::SetThemeChangeCallback(std::function<void(Theme)> cb) {
    themeChangeCb_ = std::move(cb);
}

INT_PTR SettingsDialog::Show(HWND parent, HINSTANCE hInstance) {
    EnsureClassRegistered(hInstance);

    DialogState state;
    state.config        = &config_;
    state.working       = config_.Get();
    state.hwndOwner     = parent;
    state.themeChangeCb = &themeChangeCb_;

    // The window is sized to fit measured content inside WM_CREATE (which
    // calls SetWindowPos before ShowWindow). The size we pass here is just
    // a placeholder large enough that initial control placement isn't
    // visually constrained — it's overwritten before the window is shown.
    const DWORD style   = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;
    const DWORD exStyle = WS_EX_DLGMODALFRAME | WS_EX_TOPMOST;

    HWND hwnd = CreateWindowExW(
        exStyle,
        kClassName, L"Spindlr Settings",
        style,
        CW_USEDEFAULT, CW_USEDEFAULT, kClientW, 200,
        parent, nullptr, hInstance, &state);
    if (!hwnd) return 0;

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
