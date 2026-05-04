// Spindlr — disk activity tray utility
// Copyright (c) 2026 Joe Farrell. PolyForm Noncommercial 1.0.0.

#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>

#include <memory>
#include <string>

#include "Config.h"
#include "DiskCounters.h"
#include "IconFactory.h"
#include "Notifier.h"
#include "PopupWindow.h"
#include "SettingsDialog.h"
#include "TrayIcon.h"

namespace {

constexpr wchar_t kAppName[]       = L"Spindlr";
constexpr wchar_t kWindowClass[]   = L"SpindlrMessageWindow";
constexpr wchar_t kSingleMutex[]   = L"Local\\Spindlr.SingleInstance.Mutex";
constexpr wchar_t kBroadcastMsgName[] = L"SpindlrShowPopupV1";

// Resolved at startup; nonzero means "another instance asked us to show the popup".
UINT g_broadcastMsg = 0;

// Timer IDs.
constexpr UINT_PTR kTimerSlow   = 1;        // 1 Hz: PDH sample, tooltip refresh.
constexpr UINT     kTimerSlowMs = 1000;
constexpr UINT_PTR kTimerFlash  = 2;        // 4 Hz: tray flash decision.
constexpr UINT     kTimerFlashMs = 250;

// Minimum time the active icon stays shown after activity is detected,
// to prevent epileptic strobing on bursty workloads. At 250 ms/tick this
// keeps the "lit" icon visible for ~750 ms after the last sampled burst,
// which makes brief I/O bursts (a single 1 Hz PDH sample) actually
// perceptible in the tray instead of flickering past unnoticed.
constexpr int      kMinActiveTicks = 3;     // ticks of kTimerFlashMs

struct AppState {
    HINSTANCE                          hInstance = nullptr;
    spindlr::Config                    config;
    std::unique_ptr<spindlr::DiskCounters> counters;
    std::unique_ptr<spindlr::TrayIcon> tray;
    std::unique_ptr<spindlr::PopupWindow> popup;
    std::unique_ptr<spindlr::Notifier> notifier;
    HICON                              iconIdle      = nullptr;
    HICON                              iconActive    = nullptr;
    bool                               showingActive = false;
    int                                activeHoldTicks = 0;
    // Fast-path activity counter, updated independently of the 1 Hz PDH sample
    // by reading the most recent ring-buffer value.
};

AppState* g_app = nullptr;

// Format a bytes/sec value as a short human-readable string (e.g. "12.3 MB/s").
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

void ShowAbout(HWND owner) {
    MessageBoxW(owner,
                L"Spindlr — see what's hitting your disk.\n\n"
                L"© 2026 Joe Farrell\nLicensed under PolyForm Noncommercial 1.0.0.",
                L"About Spindlr",
                MB_OK | MB_ICONINFORMATION);
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (g_broadcastMsg && msg == g_broadcastMsg) {
        if (g_app && g_app->popup) g_app->popup->ShowNearTray(hwnd);
        return 0;
    }
    switch (msg) {
    case WM_TIMER:
        if (wParam == kTimerSlow && g_app && g_app->counters) {
            g_app->counters->Sample();
            const double total = g_app->counters->SystemTotalBytesPerSec();
            std::wstring tip = L"Spindlr — " + FormatRate(total);
            if (g_app->tray) g_app->tray->SetTooltip(tip);
            if (g_app->notifier) g_app->notifier->Tick();
        } else if (wParam == kTimerFlash && g_app && g_app->tray && g_app->counters) {
            const auto& s = g_app->config.Get();
            const double total = g_app->counters->SystemTotalBytesPerSec();
            const bool active = s.flashEnabled && (total > s.flashThresholdBps);

            if (active) {
                g_app->activeHoldTicks = kMinActiveTicks;
                if (!g_app->showingActive) {
                    g_app->tray->SetIcon(g_app->iconActive);
                    g_app->showingActive = true;
                }
            } else if (g_app->activeHoldTicks > 0) {
                --g_app->activeHoldTicks;
            } else if (g_app->showingActive) {
                g_app->tray->SetIcon(g_app->iconIdle);
                g_app->showingActive = false;
            }
        }
        return 0;

    case spindlr::WM_SPINDLR_TRAY: {
        // With NOTIFYICON_VERSION_4, LOWORD(lParam) is the notification event
        // and HIWORD(lParam) is the icon ID.
        const UINT event = LOWORD(lParam);
        switch (event) {
        case NIN_SELECT:
        case NIN_KEYSELECT:
            if (g_app && g_app->popup) g_app->popup->ShowNearTray(hwnd);
            return 0;
        case WM_CONTEXTMENU:
            if (g_app && g_app->tray) g_app->tray->ShowContextMenu(hwnd);
            return 0;
        }
        return 0;
    }

    case WM_COMMAND: {
        switch (LOWORD(wParam)) {
        case spindlr::IDM_TRAY_SHOW:
            if (g_app && g_app->popup) g_app->popup->ShowNearTray(hwnd);
            return 0;
        case spindlr::IDM_TRAY_SETTINGS: {
            if (g_app) {
                const spindlr::Theme prevTheme = g_app->config.Get().theme;
                spindlr::SettingsDialog dlg(g_app->config);
                // Live preview: while the dialog is open, push every theme
                // pick straight into the popup so the change is visible
                // immediately (instead of only after the user clicks OK).
                dlg.SetThemeChangeCallback([](spindlr::Theme t) {
                    if (g_app && g_app->popup) g_app->popup->SetTheme(t);
                });
                dlg.Show(hwnd, g_app->hInstance);
                const spindlr::Theme newTheme = g_app->config.Get().theme;
                // If the user accepted, prevTheme/newTheme will have already
                // been pushed live. If they cancelled, restore the popup to
                // the saved theme so the live preview is reverted.
                if (newTheme != prevTheme && g_app->popup) {
                    g_app->popup->SetTheme(newTheme);
                } else if (g_app->popup) {
                    g_app->popup->SetTheme(g_app->config.Get().theme);
                }
            }
            return 0;
        }
        case spindlr::IDM_TRAY_ABOUT:
            ShowAbout(hwnd);
            return 0;
        case spindlr::IDM_TRAY_EXIT:
            DestroyWindow(hwnd);
            return 0;
        }
        return 0;
    }

    case WM_QUERYENDSESSION:
        return TRUE;

    case WM_ENDSESSION:
        if (g_app && g_app->tray) g_app->tray->Remove();
        return 0;

    case WM_DESTROY:
        if (g_app && g_app->tray) g_app->tray->Remove();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

HWND CreateMessageWindow(HINSTANCE hInstance) {
    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = WndProc;
    wc.hInstance     = hInstance;
    wc.lpszClassName = kWindowClass;
    if (!RegisterClassExW(&wc)) return nullptr;

    // HWND_MESSAGE windows are invisible, receive messages only.
    return CreateWindowExW(0, kWindowClass, kAppName, 0,
                           0, 0, 0, 0,
                           HWND_MESSAGE, nullptr, hInstance, nullptr);
}

} // namespace

int APIENTRY wWinMain(HINSTANCE hInstance, HINSTANCE, LPWSTR, int) {
    // Single-instance guard.
    g_broadcastMsg = RegisterWindowMessageW(kBroadcastMsgName);
    HANDLE mutex = CreateMutexW(nullptr, TRUE, kSingleMutex);
    if (!mutex || GetLastError() == ERROR_ALREADY_EXISTS) {
        // Tell the running instance to surface its popup, then exit.
        if (g_broadcastMsg) {
            PostMessageW(HWND_BROADCAST, g_broadcastMsg, 0, 0);
        }
        if (mutex) CloseHandle(mutex);
        return 0;
    }

    INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icc);

    AppState app;
    app.hInstance = hInstance;
    g_app         = &app;

    app.config.Load();

    HWND msgWnd = CreateMessageWindow(hInstance);
    if (!msgWnd) {
        ReleaseMutex(mutex);
        CloseHandle(mutex);
        return 1;
    }

    app.counters = std::make_unique<spindlr::DiskCounters>();
    app.counters->Initialize();

    app.popup = std::make_unique<spindlr::PopupWindow>(*app.counters);
    app.popup->Create(hInstance);
    app.popup->SetTheme(app.config.Get().theme);

    // Phase 3: render the tray icons procedurally so we don't depend on .ico
    // resources. 16 px is the default tray icon size; Windows will up-scale
    // for higher DPI without much loss for these simple shapes.
    app.iconIdle   = spindlr::CreateTrayIcon(spindlr::TrayIconStyle::Idle,   16);
    app.iconActive = spindlr::CreateTrayIcon(spindlr::TrayIconStyle::Active, 16);

    app.tray = std::make_unique<spindlr::TrayIcon>();
    if (!app.tray->Add(msgWnd, app.iconIdle, L"Spindlr — disk activity")) {
        DestroyWindow(msgWnd);
        ReleaseMutex(mutex);
        CloseHandle(mutex);
        return 1;
    }

    app.notifier = std::make_unique<spindlr::Notifier>(
        *app.counters, *app.tray, app.config.Get());

    // Start sampling and flash timers.
    SetTimer(msgWnd, kTimerSlow,  kTimerSlowMs,  nullptr);
    SetTimer(msgWnd, kTimerFlash, kTimerFlashMs, nullptr);

    MSG m{};
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }

    g_app = nullptr;
    if (app.iconIdle)   DestroyIcon(app.iconIdle);
    if (app.iconActive) DestroyIcon(app.iconActive);
    ReleaseMutex(mutex);
    CloseHandle(mutex);
    return static_cast<int>(m.wParam);
}
