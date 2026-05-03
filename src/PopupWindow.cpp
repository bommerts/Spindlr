#include "PopupWindow.h"

#include "DarkMode.h"
#include "DiskCounters.h"

#include <shellapi.h>
#include <shlwapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cwchar>
#include <string>
#include <vector>

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "shlwapi.lib")

namespace spindlr {

namespace {

constexpr wchar_t kClassName[] = L"SpindlrPopup";

constexpr int kPopupWidth     = 460;
constexpr int kPopupHeight    = 380;
constexpr int kPadding        = 10;
constexpr int kHeaderHeight   = 26;
constexpr int kSparkHeight    = 50;
constexpr int kPerDiskRowH    = 18;
constexpr int kMaxPerDiskRows = 4;

std::wstring FormatRate(double bps) {
    const wchar_t* unit = L"B/s";
    double v = bps;
    if (v >= 1024.0 * 1024.0 * 1024.0) { v /= 1024.0 * 1024.0 * 1024.0; unit = L"GB/s"; }
    else if (v >= 1024.0 * 1024.0)     { v /= 1024.0 * 1024.0;          unit = L"MB/s"; }
    else if (v >= 1024.0)              { v /= 1024.0;                   unit = L"KB/s"; }
    wchar_t buf[64];
    if (v >= 100.0)      swprintf_s(buf, L"%.0f %s", v, unit);
    else if (v >= 10.0)  swprintf_s(buf, L"%.1f %s", v, unit);
    else                 swprintf_s(buf, L"%.2f %s", v, unit);
    return buf;
}

HFONT CreateUiFont(int pointSize, bool bold) {
    LOGFONTW lf{};
    lf.lfHeight  = -MulDiv(pointSize, 96, 72);
    lf.lfWeight  = bold ? FW_BOLD : FW_NORMAL;
    lf.lfQuality = CLEARTYPE_QUALITY;
    wcscpy_s(lf.lfFaceName, L"Segoe UI");
    return CreateFontIndirectW(&lf);
}

} // namespace

PopupWindow::PopupWindow(DiskCounters& counters) : counters_(counters) {}

PopupWindow::~PopupWindow() {
    if (font_)     DeleteObject(font_);
    if (fontBold_) DeleteObject(fontBold_);
    if (hwnd_)     DestroyWindow(hwnd_);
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
    // Background is painted in WM_ERASEBKGND from the resolved theme palette.
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kClassName;
    RegisterClassExW(&wc); // ignore "already exists" on re-init paths

    font_     = CreateUiFont(9,  false);
    fontBold_ = CreateUiFont(11, true);

    hwnd_ = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_TOPMOST,
        kClassName, L"Spindlr",
        WS_POPUP | WS_BORDER,
        0, 0, kPopupWidth, kPopupHeight,
        nullptr, nullptr, hInstance, this);

    if (!hwnd_) return false;

    listView_ = CreateWindowExW(
        WS_EX_CLIENTEDGE,
        WC_LISTVIEWW, L"",
        WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SHOWSELALWAYS | LVS_SINGLESEL,
        0, 0, 0, 0,
        hwnd_, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(1001)),
        hInstance, nullptr);

    ListView_SetExtendedListViewStyle(listView_,
        LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    SendMessageW(listView_, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);

    LVCOLUMNW col{};
    col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
    int nextCol = 0;
    auto addCol = [&](const wchar_t* text, int width, int fmt) {
        col.pszText = const_cast<LPWSTR>(text);
        col.cx      = width;
        col.fmt     = fmt;
        ListView_InsertColumn(listView_, nextCol++, &col);
    };
    addCol(L"Process",  170, LVCFMT_LEFT);
    addCol(L"PID",       55, LVCFMT_RIGHT);
    addCol(L"Read/s",    75, LVCFMT_RIGHT);
    addCol(L"Write/s",   75, LVCFMT_RIGHT);
    addCol(L"Total/s",   75, LVCFMT_RIGHT);

    LayoutChildren();
    SetTheme(theme_);
    return true;
}

void PopupWindow::LayoutChildren() {
    if (!listView_) return;
    const int sparkBottom    = kPadding + kHeaderHeight + kSparkHeight;
    const int perDiskHeight  = kPerDiskRowH * kMaxPerDiskRows + kPadding;
    const int listTop        = sparkBottom + kPadding;
    const int listBottom     = kPopupHeight - perDiskHeight - kPadding;
    SetWindowPos(listView_, nullptr,
                 kPadding, listTop,
                 kPopupWidth - 2 * kPadding, listBottom - listTop,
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

    // Default: above and to the left of the anchor (typical taskbar bottom-right).
    RECT r{};
    r.right  = anchor.x + 16;
    r.left   = r.right - kPopupWidth;
    r.bottom = anchor.y - 16;
    r.top    = r.bottom - kPopupHeight;

    // Clamp into the work area; if the popup would go off the top, drop it
    // below the anchor (taskbar on top).
    if (r.top < mi.rcWork.top) {
        r.top    = anchor.y + 16;
        r.bottom = r.top + kPopupHeight;
    }
    if (r.left < mi.rcWork.left) {
        r.left  = mi.rcWork.left + 4;
        r.right = r.left + kPopupWidth;
    }
    if (r.right > mi.rcWork.right) {
        r.right = mi.rcWork.right - 4;
        r.left  = r.right - kPopupWidth;
    }
    if (r.bottom > mi.rcWork.bottom) {
        r.bottom = mi.rcWork.bottom - 4;
        r.top    = r.bottom - kPopupHeight;
    }
    return r;
}

void PopupWindow::ShowNearTray(HWND trayOwner) {
    if (!hwnd_) return;

    RECT r = ComputeAnchor(trayOwner);
    SetWindowPos(hwnd_, HWND_TOPMOST, r.left, r.top,
                 r.right - r.left, r.bottom - r.top,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);

    RefreshData();
    SetForegroundWindow(hwnd_);
    SetTimer(hwnd_, kRefreshTimer, kRefreshTimerMs, nullptr);
}

void PopupWindow::Hide() {
    if (!hwnd_) return;
    KillTimer(hwnd_, kRefreshTimer);
    ShowWindow(hwnd_, SW_HIDE);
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
    }
    if (hwnd_) {
        EnableDarkTitleBar(hwnd_, dark_);
        InvalidateRect(hwnd_, nullptr, TRUE);
    }
}

void PopupWindow::RefreshData() {
    if (!listView_) return;

    SendMessageW(listView_, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(listView_);

    const auto top = counters_.TopProcesses(50);
    LVITEMW item{};
    item.mask = LVIF_TEXT;

    int row = 0;
    for (const auto& p : top) {
        item.iItem    = row;
        item.iSubItem = 0;
        item.pszText  = const_cast<LPWSTR>(p.name.c_str());
        ListView_InsertItem(listView_, &item);

        wchar_t buf[64];
        swprintf_s(buf, L"%u", p.pid);
        ListView_SetItemText(listView_, row, 1, buf);

        std::wstring r = FormatRate(p.readBytesPerSec);
        std::wstring w = FormatRate(p.writeBytesPerSec);
        std::wstring t = FormatRate(p.totalBytesPerSec());
        ListView_SetItemText(listView_, row, 2, const_cast<LPWSTR>(r.c_str()));
        ListView_SetItemText(listView_, row, 3, const_cast<LPWSTR>(w.c_str()));
        ListView_SetItemText(listView_, row, 4, const_cast<LPWSTR>(t.c_str()));
        ++row;
    }

    SendMessageW(listView_, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void PopupWindow::OnPaint() {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd_, &ps);

    RECT client;
    GetClientRect(hwnd_, &client);

    const ThemeBrushes& br = GetThemeBrushes(dark_);
    const COLORREF sparkBg     = dark_ ? RGB(38, 38, 40)   : RGB(245, 247, 250);
    const COLORREF sparkFrame  = dark_ ? RGB(70, 70, 75)   : RGB(200, 205, 215);
    const COLORREF sparkLine   = dark_ ? RGB(120, 180, 255): RGB(60,  140, 240);
    const COLORREF perDiskFg   = dark_ ? RGB(210, 210, 210): RGB(60,  60,  70);
    const COLORREF subFg       = br.subFg;

    SetBkMode(hdc, TRANSPARENT);

    // ----- Header -----
    HFONT oldFont = static_cast<HFONT>(SelectObject(hdc, fontBold_));
    SetTextColor(hdc, br.fg);

    std::wstring header = L"Disk activity   " + FormatRate(counters_.SystemTotalBytesPerSec());
    RECT headerRect{ kPadding, kPadding,
                     client.right - kPadding, kPadding + kHeaderHeight };
    DrawTextW(hdc, header.c_str(), -1, &headerRect,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    // ----- Sparkline -----
    SelectObject(hdc, font_);
    RECT sparkRect{ kPadding, kPadding + kHeaderHeight,
                    client.right - kPadding,
                    kPadding + kHeaderHeight + kSparkHeight };

    HBRUSH bgBrush = CreateSolidBrush(sparkBg);
    FillRect(hdc, &sparkRect, bgBrush);
    DeleteObject(bgBrush);

    HPEN frame = CreatePen(PS_SOLID, 1, sparkFrame);
    HPEN oldPen = static_cast<HPEN>(SelectObject(hdc, frame));
    HBRUSH oldBrush = static_cast<HBRUSH>(SelectObject(hdc, GetStockObject(NULL_BRUSH)));
    Rectangle(hdc, sparkRect.left, sparkRect.top, sparkRect.right, sparkRect.bottom);
    SelectObject(hdc, oldPen);
    SelectObject(hdc, oldBrush);
    DeleteObject(frame);

    const auto& history = counters_.History();
    if (history.size() >= 2) {
        double maxV = 0.0;
        for (double v : history) if (v > maxV) maxV = v;
        if (maxV < 1.0) maxV = 1.0;

        const int sparkW = sparkRect.right  - sparkRect.left - 2;
        const int sparkH = sparkRect.bottom - sparkRect.top  - 2;
        const int x0     = sparkRect.left + 1;
        const int y0     = sparkRect.top  + 1;

        std::vector<POINT> pts;
        pts.reserve(history.size());
        const size_t denom = std::max<size_t>(history.size() - 1, 1);
        for (size_t i = 0; i < history.size(); ++i) {
            const int x = x0 + static_cast<int>(static_cast<double>(i) * sparkW / denom);
            const int y = y0 + sparkH -
                          static_cast<int>(history[i] / maxV * sparkH);
            pts.push_back({ x, y });
        }
        HPEN linePen = CreatePen(PS_SOLID, 2, sparkLine);
        HPEN oldLinePen = static_cast<HPEN>(SelectObject(hdc, linePen));
        Polyline(hdc, pts.data(), static_cast<int>(pts.size()));
        SelectObject(hdc, oldLinePen);
        DeleteObject(linePen);

        // Peak label (top-right of sparkline).
        std::wstring peak = L"peak " + FormatRate(maxV);
        RECT peakRect = sparkRect;
        peakRect.right -= 4;
        peakRect.top   += 2;
        SetTextColor(hdc, subFg);
        DrawTextW(hdc, peak.c_str(), -1, &peakRect,
                  DT_RIGHT | DT_TOP | DT_SINGLELINE);
    }

    // ----- Per-disk rows (bottom of popup) -----
    const auto disks = counters_.PerDiskTotals();
    const int rowsTop = client.bottom - kPadding -
                        kPerDiskRowH * kMaxPerDiskRows;
    SetTextColor(hdc, perDiskFg);
    int yRow = rowsTop;
    int shown = 0;
    for (const auto& d : disks) {
        if (shown >= kMaxPerDiskRows) break;
        wchar_t line[256];
        swprintf_s(line, L"%-14ls   R %8ls    W %8ls    \u03A3 %8ls",
                   d.instance.c_str(),
                   FormatRate(d.readBytesPerSec).c_str(),
                   FormatRate(d.writeBytesPerSec).c_str(),
                   FormatRate(d.totalBytesPerSec()).c_str());
        RECT lineRect{ kPadding, yRow,
                       client.right - kPadding, yRow + kPerDiskRowH };
        DrawTextW(hdc, line, -1, &lineRect,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        yRow += kPerDiskRowH;
        ++shown;
    }
    if (shown == 0) {
        RECT lineRect{ kPadding, rowsTop,
                       client.right - kPadding, rowsTop + kPerDiskRowH };
        DrawTextW(hdc, L"(no disk activity)", -1, &lineRect,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    }

    SelectObject(hdc, oldFont);
    EndPaint(hwnd_, &ps);
}

LRESULT PopupWindow::WndProc(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_PAINT:
        OnPaint();
        return 0;

    case WM_ERASEBKGND: {
        HDC hdc = reinterpret_cast<HDC>(wParam);
        RECT rc;
        GetClientRect(hwnd_, &rc);
        const ThemeBrushes& br = GetThemeBrushes(dark_);
        FillRect(hdc, &rc, br.bg);
        return 1;
    }

    case WM_TIMER:
        if (wParam == kRefreshTimer) {
            RefreshData();
        }
        return 0;

    case WM_ACTIVATE:
        // Hide when we lose focus (click-away dismiss).
        if (LOWORD(wParam) == WA_INACTIVE) {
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
        if (hdr && hdr->idFrom == 1001 && hdr->code == NM_RETURN) {
            // TODO: launch resmon.exe filtered to selected PID.
        }
        return 0;
    }

    case WM_CLOSE:
        Hide();
        return 0;

    case WM_DESTROY:
        hwnd_ = nullptr;
        return 0;
    }
    return DefWindowProcW(hwnd_, msg, wParam, lParam);
}

} // namespace spindlr
