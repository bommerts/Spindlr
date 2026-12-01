#include "PopupWindow.h"

#include "DarkMode.h"
#include "DiskCounters.h"
#include "Format.h"

#include <shellapi.h>
#include <shlwapi.h>
#include <uxtheme.h>
#include <windowsx.h>

#include <algorithm>
#include <cwchar>
#include <string>

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "shlwapi.lib")

namespace spindlr {

namespace {

constexpr wchar_t kClassName[] = L"SpindlrPopup";
constexpr UINT_PTR kListViewId = 1001;

// Logical dimensions at 96 DPI.
constexpr int kPopupWidth     = 472;
constexpr int kPopupHeight    = 384;
constexpr int kPadding        = 10;
constexpr int kHeaderHeight   = 26;
constexpr int kSparkHeight    = 50;
constexpr int kPerDiskRowH    = 18;
constexpr int kMaxPerDiskRows = 4;
constexpr size_t kMaxListRows = 50;

constexpr int kColWidths96[5] = { 166, 54, 76, 76, 76 };

HFONT CreateUiFont(int pointSize, bool bold, UINT dpi) {
    LOGFONTW lf{};
    lf.lfHeight  = -MulDiv(pointSize, static_cast<int>(dpi), 72);
    lf.lfWeight  = bold ? FW_BOLD : FW_NORMAL;
    lf.lfQuality = CLEARTYPE_QUALITY;
    wcscpy_s(lf.lfFaceName, L"Segoe UI");
    return CreateFontIndirectW(&lf);
}

} // namespace

PopupWindow::PopupWindow(DiskCounters& counters) : counters_(counters) {}

PopupWindow::~PopupWindow() {
    // Destroy the window before freeing fonts/bitmaps it references.
    if (hwnd_) DestroyWindow(hwnd_);
    ReleaseBackBuffer();
    if (font_)     DeleteObject(font_);
    if (fontBold_) DeleteObject(fontBold_);
}

int PopupWindow::Scale(int px) const {
    return MulDiv(px, static_cast<int>(dpi_), 96);
}

void PopupWindow::ReleaseBackBuffer() {
    if (backBmp_) {
        DeleteObject(backBmp_);
        backBmp_ = nullptr;
    }
    backW_ = 0;
    backH_ = 0;
}

void PopupWindow::RebuildFonts() {
    HFONT newFont     = CreateUiFont(9,  false, dpi_);
    HFONT newFontBold = CreateUiFont(11, true,  dpi_);

    if (listView_ && newFont) {
        SendMessageW(listView_, WM_SETFONT, reinterpret_cast<WPARAM>(newFont), TRUE);
    }
    if (font_)     DeleteObject(font_);
    if (fontBold_) DeleteObject(fontBold_);
    font_     = newFont;
    fontBold_ = newFontBold;
}

void PopupWindow::UpdateColumnWidths() {
    if (!listView_) return;
    for (int i = 0; i < 5; ++i) {
        ListView_SetColumnWidth(listView_, i, Scale(kColWidths96[i]));
    }
}

LRESULT CALLBACK PopupWindow::WndProcThunk(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    PopupWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = reinterpret_cast<PopupWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<PopupWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->WndProc(msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

bool PopupWindow::Create(HINSTANCE hInstance) {
    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_DROPSHADOW;
    wc.lpfnWndProc   = &PopupWindow::WndProcThunk;
    wc.hInstance     = hInstance;
    wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kClassName;
    RegisterClassExW(&wc); // ignore "already exists" on re-init paths

    hwnd_ = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_TOPMOST,
        kClassName, L"Spindlr",
        WS_POPUP | WS_BORDER | WS_CLIPCHILDREN,
        0, 0, kPopupWidth, kPopupHeight,
        nullptr, nullptr, hInstance, this);

    if (!hwnd_) return false;

    UINT d = GetDpiForWindow(hwnd_);
    dpi_ = d ? d : 96;
    RebuildFonts();

    listView_ = CreateWindowExW(
        WS_EX_CLIENTEDGE,
        WC_LISTVIEWW, L"",
        WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SHOWSELALWAYS | LVS_SINGLESEL,
        0, 0, 0, 0,
        hwnd_, reinterpret_cast<HMENU>(kListViewId),
        hInstance, nullptr);

    ListView_SetExtendedListViewStyle(listView_,
        LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    SendMessageW(listView_, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);

    headerHwnd_ = ListView_GetHeader(listView_);

    LVCOLUMNW col{};
    col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
    const wchar_t* colNames[5] = { L"Process", L"PID", L"Read/s", L"Write/s", L"Total/s" };
    const int      colFmts[5]  = { LVCFMT_LEFT, LVCFMT_RIGHT, LVCFMT_RIGHT, LVCFMT_RIGHT, LVCFMT_RIGHT };
    for (int i = 0; i < 5; ++i) {
        col.pszText = const_cast<LPWSTR>(colNames[i]);
        col.cx      = Scale(kColWidths96[i]);
        col.fmt     = colFmts[i];
        ListView_InsertColumn(listView_, i, &col);
    }

    SetWindowPos(hwnd_, nullptr, 0, 0, Scale(kPopupWidth), Scale(kPopupHeight),
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    LayoutChildren();
    SetTheme(theme_);
    return true;
}

void PopupWindow::LayoutChildren() {
    if (!listView_ || !hwnd_) return;
    RECT client{};
    GetClientRect(hwnd_, &client);
    const int pad           = Scale(kPadding);
    const int headerH       = Scale(kHeaderHeight);
    const int sparkH        = Scale(kSparkHeight);
    const int perDiskRowH   = Scale(kPerDiskRowH);
    const int sparkBottom   = pad + headerH + sparkH;
    const int perDiskHeight = perDiskRowH * kMaxPerDiskRows + pad;
    const int listTop       = sparkBottom + pad;
    const int listBottom    = std::max(listTop + 20, static_cast<int>(client.bottom) - perDiskHeight - pad);

    SetWindowPos(listView_, nullptr,
                 pad, listTop,
                 std::max(20, static_cast<int>(client.right) - 2 * pad),
                 listBottom - listTop,
                 SWP_NOZORDER | SWP_NOACTIVATE);
}

RECT PopupWindow::ComputeAnchor(HWND trayOwner) const {
    RECT iconRect{};
    NOTIFYICONIDENTIFIER nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd   = trayOwner;
    nid.uID    = 1;
    HRESULT hr = Shell_NotifyIconGetRect(&nid, &iconRect);

    POINT anchor{};
    if (SUCCEEDED(hr)) {
        anchor.x = iconRect.left + (iconRect.right  - iconRect.left) / 2;
        anchor.y = iconRect.top  + (iconRect.bottom - iconRect.top)  / 2;
    } else {
        GetCursorPos(&anchor);
    }

    HMONITOR mon = MonitorFromPoint(anchor, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{ sizeof(mi) };
    GetMonitorInfoW(mon, &mi);

    const int w   = Scale(kPopupWidth);
    const int h   = Scale(kPopupHeight);
    const int gap = Scale(16);
    const int edge = Scale(4);

    // Default: above and to the left of the anchor (typical taskbar bottom-right).
    RECT r{};
    r.right  = anchor.x + gap;
    r.left   = r.right - w;
    r.bottom = anchor.y - gap;
    r.top    = r.bottom - h;

    // Clamp into the work area; if the popup would go off the top, drop it
    // below the anchor (taskbar on top).
    if (r.top < mi.rcWork.top) {
        r.top    = anchor.y + gap;
        r.bottom = r.top + h;
    }
    if (r.left < mi.rcWork.left) {
        r.left  = mi.rcWork.left + edge;
        r.right = r.left + w;
    }
    if (r.right > mi.rcWork.right) {
        r.right = mi.rcWork.right - edge;
        r.left  = r.right - w;
    }
    if (r.bottom > mi.rcWork.bottom) {
        r.bottom = mi.rcWork.bottom - edge;
        r.top    = r.bottom - h;
    }
    return r;
}

void PopupWindow::ShowNearTray(HWND trayOwner, bool fromTrayClick) {
    if (!hwnd_) return;

    if (IsVisible()) {
        Hide();
        return;
    }

    // Clicking the tray icon while the popup is open deactivates the popup
    // moments before NIN_SELECT arrives. Treat that click as a toggle-close
    // instead of immediately popping back open.
    if (fromTrayClick && (GetTickCount64() - lastDeactivateTick_ < 250)) {
        return;
    }

    // Refresh theme in case Theme::System changed while hidden.
    if (theme_ == Theme::System) {
        const bool sysDark = ResolveDark(theme_);
        if (sysDark != dark_) {
            SetTheme(theme_);
        }
    }

    RECT r = ComputeAnchor(trayOwner);
    SetWindowPos(hwnd_, HWND_TOPMOST, r.left, r.top,
                 r.right - r.left, r.bottom - r.top,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    LayoutChildren();

    lastGeneration_ = 0; // force fresh populate on open
    RefreshData();
    SetForegroundWindow(hwnd_);
}

void PopupWindow::Hide() {
    if (!hwnd_) return;
    ShowWindow(hwnd_, SW_HIDE);
}

void PopupWindow::OnNewSample() {
    if (!IsVisible()) return;
    if (lastGeneration_ == counters_.Generation()) return;
    RefreshData();
}

void PopupWindow::SetTheme(Theme theme) {
    theme_ = theme;
    dark_  = ResolveDark(theme);
    if (listView_) {
        const ThemeBrushes& br = GetThemeBrushes(dark_);
        ListView_SetBkColor    (listView_, br.ctlBgColor);
        ListView_SetTextBkColor(listView_, br.ctlBgColor);
        ListView_SetTextColor  (listView_, br.fg);
        ApplyDarkExplorerTheme(listView_, dark_);
        if (headerHwnd_) {
            SetWindowTheme(headerHwnd_, dark_ ? L"DarkMode_ItemsView" : L"Explorer", nullptr);
            InvalidateRect(headerHwnd_, nullptr, TRUE);
        }
        InvalidateRect(listView_, nullptr, TRUE);
    }
    if (hwnd_) {
        EnableDarkTitleBar(hwnd_, dark_);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void PopupWindow::RefreshData() {
    if (!listView_) return;

    lastGeneration_ = counters_.Generation();

    // Remember selected PID so in-place refresh preserves user selection.
    unsigned int selectedPid = 0;
    bool hasSelection = false;
    const int selIdx = ListView_GetNextItem(listView_, -1, LVNI_SELECTED);
    if (selIdx >= 0) {
        LVITEMW selItem{};
        selItem.mask  = LVIF_PARAM;
        selItem.iItem = selIdx;
        if (ListView_GetItem(listView_, &selItem)) {
            selectedPid  = static_cast<unsigned int>(selItem.lParam);
            hasSelection = true;
        }
    }

    const auto& procs = counters_.Processes();
    const size_t count = (std::min)(procs.size(), kMaxListRows);

    SendMessageW(listView_, WM_SETREDRAW, FALSE, 0);

    int existing = ListView_GetItemCount(listView_);
    int newSelIdx = -1;

    wchar_t pidBuf[32];
    wchar_t readBuf[64];
    wchar_t writeBuf[64];
    wchar_t totalBuf[64];

    for (size_t i = 0; i < count; ++i) {
        const auto& p = procs[i];
        const int row = static_cast<int>(i);

        LVITEMW item{};
        item.mask     = LVIF_TEXT | LVIF_PARAM;
        item.iItem    = row;
        item.iSubItem = 0;
        item.pszText  = const_cast<LPWSTR>(p.name.c_str());
        item.lParam   = static_cast<LPARAM>(p.pid);

        if (row < existing) {
            ListView_SetItem(listView_, &item);
        } else {
            ListView_InsertItem(listView_, &item);
        }

        swprintf_s(pidBuf, L"%u", p.pid);
        FormatRateBuf(p.readBytesPerSec,    readBuf,  _countof(readBuf));
        FormatRateBuf(p.writeBytesPerSec,   writeBuf, _countof(writeBuf));
        FormatRateBuf(p.totalBytesPerSec(), totalBuf, _countof(totalBuf));

        ListView_SetItemText(listView_, row, 1, pidBuf);
        ListView_SetItemText(listView_, row, 2, readBuf);
        ListView_SetItemText(listView_, row, 3, writeBuf);
        ListView_SetItemText(listView_, row, 4, totalBuf);

        if (hasSelection && p.pid == selectedPid) {
            newSelIdx = row;
        }
    }

    while (existing > static_cast<int>(count)) {
        ListView_DeleteItem(listView_, --existing);
    }

    if (hasSelection) {
        if (selIdx >= 0 && selIdx < static_cast<int>(count) && selIdx != newSelIdx) {
            ListView_SetItemState(listView_, selIdx, 0, LVIS_SELECTED | LVIS_FOCUSED);
        }
        if (newSelIdx >= 0) {
            ListView_SetItemState(listView_, newSelIdx, LVIS_SELECTED, LVIS_SELECTED);
        }
    }

    SendMessageW(listView_, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(listView_, nullptr, FALSE);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void PopupWindow::OnPaint() {
    PAINTSTRUCT ps;
    HDC screenDc = BeginPaint(hwnd_, &ps);

    RECT client{};
    GetClientRect(hwnd_, &client);
    const int w = client.right - client.left;
    const int h = client.bottom - client.top;
    if (w <= 0 || h <= 0) {
        EndPaint(hwnd_, &ps);
        return;
    }

    // Double-buffer off-screen to prevent flicker and text smearing.
    HDC memDc = CreateCompatibleDC(screenDc);
    if (!backBmp_ || backW_ != w || backH_ != h) {
        ReleaseBackBuffer();
        backBmp_ = CreateCompatibleBitmap(screenDc, w, h);
        backW_   = w;
        backH_   = h;
    }
    HBITMAP oldBmp = static_cast<HBITMAP>(SelectObject(memDc, backBmp_));

    const ThemeBrushes& br = GetThemeBrushes(dark_);
    const COLORREF sparkBg    = dark_ ? RGB(38, 38, 40)    : RGB(245, 247, 250);
    const COLORREF sparkFrame = dark_ ? RGB(70, 70, 75)    : RGB(200, 205, 215);
    const COLORREF sparkLine  = dark_ ? RGB(120, 180, 255) : RGB(60,  140, 240);
    const COLORREF perDiskFg  = dark_ ? RGB(210, 210, 210) : RGB(60,  60,  70);

    // Clear full client surface before drawing.
    FillRect(memDc, &client, br.bg);
    SetBkMode(memDc, TRANSPARENT);

    const int pad         = Scale(kPadding);
    const int headerH     = Scale(kHeaderHeight);
    const int sparkH      = Scale(kSparkHeight);
    const int perDiskRowH = Scale(kPerDiskRowH);

    // ----- Header -----
    HFONT oldFont = static_cast<HFONT>(SelectObject(memDc, fontBold_));
    SetTextColor(memDc, br.fg);

    wchar_t rateBuf[64];
    FormatRateBuf(counters_.SystemTotalBytesPerSec(), rateBuf, _countof(rateBuf));
    wchar_t headerText[128];
    swprintf_s(headerText, L"Disk activity   %ls", rateBuf);

    RECT headerRect{ pad, pad, client.right - pad, pad + headerH };
    DrawTextW(memDc, headerText, -1, &headerRect,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    // ----- Sparkline -----
    SelectObject(memDc, font_);
    RECT sparkRect{ pad, pad + headerH,
                    client.right - pad,
                    pad + headerH + sparkH };

    HGDIOBJ oldBrush = SelectObject(memDc, GetStockObject(DC_BRUSH));
    HGDIOBJ oldPen   = SelectObject(memDc, GetStockObject(DC_PEN));

    SetDCBrushColor(memDc, sparkBg);
    SetDCPenColor(memDc, sparkFrame);
    Rectangle(memDc, sparkRect.left, sparkRect.top, sparkRect.right, sparkRect.bottom);

    const auto& history = counters_.History();
    if (history.size() >= 2) {
        double maxV = 0.0;
        for (double v : history) {
            if (v > maxV) maxV = v;
        }
        if (maxV < 1.0) maxV = 1.0;

        const int sparkW = (std::max)(1, static_cast<int>(sparkRect.right - sparkRect.left) - 2);
        const int sparkInnerH = (std::max)(1, static_cast<int>(sparkRect.bottom - sparkRect.top) - 2);
        const int x0 = sparkRect.left + 1;
        const int y0 = sparkRect.top  + 1;

        POINT pts[DiskCounters::kHistoryCapacity];
        const size_t n = std::min(history.size(), DiskCounters::kHistoryCapacity);
        const size_t denom = std::max<size_t>(n - 1, 1);
        for (size_t i = 0; i < n; ++i) {
            pts[i].x = x0 + static_cast<int>(static_cast<double>(i) * sparkW / denom);
            pts[i].y = y0 + sparkInnerH - static_cast<int>(history[i] / maxV * sparkInnerH);
        }

        HPEN linePen = CreatePen(PS_SOLID, (std::max)(1, Scale(2)), sparkLine);
        HGDIOBJ prevLinePen = SelectObject(memDc, linePen);
        Polyline(memDc, pts, static_cast<int>(n));
        SelectObject(memDc, prevLinePen);
        DeleteObject(linePen);

        // Peak label (top-right of sparkline).
        wchar_t peakRate[64];
        FormatRateBuf(maxV, peakRate, _countof(peakRate));
        wchar_t peakText[96];
        swprintf_s(peakText, L"peak %ls", peakRate);

        RECT peakRect = sparkRect;
        peakRect.right -= Scale(4);
        peakRect.top   += Scale(2);
        SetTextColor(memDc, br.subFg);
        DrawTextW(memDc, peakText, -1, &peakRect,
                  DT_RIGHT | DT_TOP | DT_SINGLELINE);
    }

    SelectObject(memDc, oldPen);
    SelectObject(memDc, oldBrush);

    // ----- Per-disk rows (bottom of popup) -----
    const auto& disks = counters_.PerDiskTotals();
    const int rowsTop = client.bottom - pad - perDiskRowH * kMaxPerDiskRows;
    SetTextColor(memDc, perDiskFg);
    int yRow  = rowsTop;
    int shown = 0;
    wchar_t rBuf[64], wBuf[64], tBuf[64], line[256];
    for (const auto& d : disks) {
        if (shown >= kMaxPerDiskRows) break;
        FormatRateBuf(d.readBytesPerSec,    rBuf, _countof(rBuf));
        FormatRateBuf(d.writeBytesPerSec,   wBuf, _countof(wBuf));
        FormatRateBuf(d.totalBytesPerSec(), tBuf, _countof(tBuf));
        swprintf_s(line, L"%-14ls   R %8ls    W %8ls    \u03A3 %8ls",
                   d.instance.c_str(), rBuf, wBuf, tBuf);
        RECT lineRect{ pad, yRow, client.right - pad, yRow + perDiskRowH };
        DrawTextW(memDc, line, -1, &lineRect,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        yRow += perDiskRowH;
        ++shown;
    }
    if (shown == 0) {
        RECT lineRect{ pad, rowsTop, client.right - pad, rowsTop + perDiskRowH };
        DrawTextW(memDc, L"(no disk activity)", -1, &lineRect,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    }

    SelectObject(memDc, oldFont);

    BitBlt(screenDc, 0, 0, w, h, memDc, 0, 0, SRCCOPY);
    SelectObject(memDc, oldBmp);
    DeleteDC(memDc);

    EndPaint(hwnd_, &ps);
}

LRESULT PopupWindow::WndProc(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_PAINT:
        OnPaint();
        return 0;

    case WM_ERASEBKGND:
        // OnPaint double-buffers and paints the entire client area.
        return 1;

    case WM_DPICHANGED: {
        dpi_ = HIWORD(wParam);
        if (!dpi_) dpi_ = 96;
        RebuildFonts();
        UpdateColumnWidths();
        const auto* suggested = reinterpret_cast<const RECT*>(lParam);
        if (suggested) {
            SetWindowPos(hwnd_, nullptr,
                         suggested->left, suggested->top,
                         Scale(kPopupWidth), Scale(kPopupHeight),
                         SWP_NOZORDER | SWP_NOACTIVATE);
        }
        LayoutChildren();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
    }

    case WM_ACTIVATE:
        // Hide when we lose focus (click-away dismiss).
        if (LOWORD(wParam) == WA_INACTIVE) {
            lastDeactivateTick_ = GetTickCount64();
            Hide();
        }
        return 0;

    case WM_KEYDOWN:
        if (wParam == VK_ESCAPE) {
            Hide();
            return 0;
        }
        break;

    case WM_NOTIFY: {
        auto* hdr = reinterpret_cast<NMHDR*>(lParam);
        if (!hdr) return 0;

        if (hdr->idFrom == kListViewId) {
            if (hdr->code == LVN_KEYDOWN) {
                const auto* kd = reinterpret_cast<NMLVKEYDOWN*>(lParam);
                if (kd->wVKey == VK_ESCAPE) {
                    Hide();
                    return 0;
                }
            } else if (hdr->code == NM_RETURN || hdr->code == NM_DBLCLK) {
                ShellExecuteW(nullptr, L"open", L"resmon.exe", nullptr, nullptr, SW_SHOWNORMAL);
                Hide();
                return 0;
            }
        }

        // Custom-draw the ListView header in dark mode so column headers match.
        if (dark_ && headerHwnd_ && hdr->hwndFrom == headerHwnd_ && hdr->code == NM_CUSTOMDRAW) {
            auto* cd = reinterpret_cast<NMCUSTOMDRAW*>(lParam);
            if (cd->dwDrawStage == CDDS_PREPAINT) {
                return CDRF_NOTIFYITEMDRAW;
            }
            if (cd->dwDrawStage == CDDS_ITEMPREPAINT) {
                const ThemeBrushes& br = GetThemeBrushes(true);
                HGDIOBJ oldBr  = SelectObject(cd->hdc, GetStockObject(DC_BRUSH));
                HGDIOBJ oldPen = SelectObject(cd->hdc, GetStockObject(DC_PEN));

                SetDCBrushColor(cd->hdc, RGB(42, 42, 46));
                FillRect(cd->hdc, &cd->rc, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));

                SetDCPenColor(cd->hdc, RGB(70, 70, 75));
                MoveToEx(cd->hdc, cd->rc.right - 1, cd->rc.top, nullptr);
                LineTo(cd->hdc, cd->rc.right - 1, cd->rc.bottom);
                MoveToEx(cd->hdc, cd->rc.left, cd->rc.bottom - 1, nullptr);
                LineTo(cd->hdc, cd->rc.right, cd->rc.bottom - 1);

                SelectObject(cd->hdc, oldPen);
                SelectObject(cd->hdc, oldBr);

                wchar_t text[64]{};
                HDITEMW hdi{};
                hdi.mask       = HDI_TEXT | HDI_FORMAT;
                hdi.pszText    = text;
                hdi.cchTextMax = _countof(text);
                Header_GetItem(headerHwnd_, static_cast<int>(cd->dwItemSpec), &hdi);

                RECT textRc = cd->rc;
                InflateRect(&textRc, -Scale(6), 0);
                UINT fmt = DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;
                fmt |= (hdi.fmt & HDF_RIGHT) ? DT_RIGHT : DT_LEFT;

                SetBkMode(cd->hdc, TRANSPARENT);
                SetTextColor(cd->hdc, br.fg);
                HGDIOBJ oldF = SelectObject(cd->hdc, font_);
                DrawTextW(cd->hdc, text, -1, &textRc, fmt);
                SelectObject(cd->hdc, oldF);

                return CDRF_SKIPDEFAULT;
            }
        }
        return 0;
    }

    case WM_CLOSE:
        Hide();
        return 0;

    case WM_DESTROY:
        ReleaseBackBuffer();
        hwnd_       = nullptr;
        listView_   = nullptr;
        headerHwnd_ = nullptr;
        return 0;
    }
    return DefWindowProcW(hwnd_, msg, wParam, lParam);
}

} // namespace spindlr
