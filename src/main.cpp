// Spindlr - disk activity tray utility
// Copyright (c) 2026 Joe Farrell. PolyForm Noncommercial 1.0.0.

#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>

#include <algorithm>
#include <memory>
#include <string>

#include "Config.h"
#include "DiskCounters.h"
#include "Format.h"
#include "IconFactory.h"
#include "Notifier.h"
#include "PopupWindow.h"
#include "ResourceIds.h"
#include "SettingsDialog.h"
#include "TrayIcon.h"

#ifndef SPINDLR_VERSION_WSTR
#define SPINDLR_VERSION_WSTR L"0.2.1"
#endif

namespace {

constexpr wchar_t kAppName[]          = L"Spindlr";
constexpr wchar_t kWindowClass[]      = L"SpindlrHiddenOwner";
constexpr wchar_t kSingleMutex[]      = L"Local\\Spindlr.SingleInstance.Mutex";
constexpr wchar_t kBroadcastMsgName[] = L"SpindlrShowPopupV1";

// Registered window messages for cross-instance wake-up and Explorer restart.
UINT g_broadcastMsg      = 0;
UINT g_taskbarCreatedMsg = 0;

// Timer IDs.
constexpr UINT_PTR kTimerSample    = 1; // Periodic PDH sampling + tooltip + notifier.
constexpr UINT_PTR kTimerFlashHold = 2; // One-shot hold-off timer to return icon to idle.
constexpr UINT     kFlashHoldMs    = 750;
constexpr int      kInitRetryTicks = 5;

struct AppState {
    HINSTANCE                              hInstance = nullptr;
    spindlr::Config                        config;
    std::unique_ptr<spindlr::DiskCounters> counters;
    std::unique_ptr<spindlr::TrayIcon>     tray;
    std::unique_ptr<spindlr::PopupWindow>  popup;
    std::unique_ptr<spindlr::Notifier>     notifier;
    HICON                                  iconIdle        = nullptr;
    HICON                                  iconActive      = nullptr;
    bool                                   showingActive   = false;
    bool                                   holdTimerActive = false;
    int                                    initRetryCount  = 0;
};

AppState* g_app = nullptr;

void UpdateFlashIcon(HWND hwnd, bool active) {
    if (!g_app || !g_app->tray) return;

    if (active) {
        if (g_app->holdTimerActive) {
            KillTimer(hwnd, kTimerFlashHold);
            g_app->holdTimerActive = false;
        }
        if (!g_app->showingActive) {
            g_app->tray->SetIcon(g_app->iconActive);
            g_app->showingActive = true;
        }
    } else if (g_app->showingActive) {
        const auto& s = g_app->config.Get();
        if (!s.flashEnabled) {
            // Immediately return to idle when flash is disabled in Settings.
            if (g_app->holdTimerActive) {
                KillTimer(hwnd, kTimerFlashHold);
                g_app->holdTimerActive = false;
            }
            g_app->tray->SetIcon(g_app->iconIdle);
            g_app->showingActive = false;
        } else if (!g_app->holdTimerActive) {
            // Keep the lit icon visible briefly so single-tick bursts stay perceptible.
            SetTimer(hwnd, kTimerFlashHold, kFlashHoldMs, nullptr);
            g_app->holdTimerActive = true;
        }
    }
}

void ShowAbout(HWND owner) {
    MessageBoxW(owner,
                L"Spindlr v" SPINDLR_VERSION_WSTR L" - see what's hitting your disk.\n\n"
                L"Copyright (c) 2026 Joe Farrell\n"
                L"Licensed under PolyForm Noncommercial 1.0.0.",
                L"About Spindlr",
                MB_OK | MB_ICONINFORMATION);
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (g_broadcastMsg && msg == g_broadcastMsg) {
        if (g_app && g_app->popup) g_app->popup->ShowNearTray(hwnd, false);
        return 0;
    }
    if (g_taskbarCreatedMsg && msg == g_taskbarCreatedMsg) {
        // Explorer restarted: restore the tray icon automatically.
        if (g_app && g_app->tray) g_app->tray->Restore();
        return 0;
    }

    switch (msg) {
    case WM_TIMER:
        if (wParam == kTimerSample && g_app && g_app->counters) {
            if (g_app->tray) g_app->tray->RetryIfMissing();
            if (!g_app->counters->IsInitialized()) {
                if (++g_app->initRetryCount >= kInitRetryTicks) {
                    g_app->initRetryCount = 0;
                    g_app->counters->Initialize();
                }
                return 0;
            }

            if (g_app->counters->Sample(g_app->config.Get().sampleIntervalMs)) {
                const double total = g_app->counters->SystemTotalBytesPerSec();
                wchar_t rateBuf[64];
                spindlr::FormatRateBuf(total, rateBuf, _countof(rateBuf));

                wchar_t tipBuf[128];
                swprintf_s(tipBuf, L"Spindlr - %ls", rateBuf);
                if (g_app->tray) g_app->tray->SetTooltip(tipBuf);

                const auto& s = g_app->config.Get();
                const bool active = s.flashEnabled && (total > s.flashThresholdBps);
                UpdateFlashIcon(hwnd, active);
            } else {
                if (g_app->tray) g_app->tray->SetTooltip(L"Spindlr - disk data unavailable, retrying");
                UpdateFlashIcon(hwnd, false);
            }
            if (g_app->popup) g_app->popup->OnNewSample();
            if (g_app->notifier) g_app->notifier->Tick();
        } else if (wParam == kTimerFlashHold && g_app && g_app->tray) {
            KillTimer(hwnd, kTimerFlashHold);
            g_app->holdTimerActive = false;
            if (g_app->showingActive) {
                g_app->tray->SetIcon(g_app->iconIdle);
                g_app->showingActive = false;
            }
        }
        return 0;

    case WM_SETTINGCHANGE:
        // Live-update popup when Windows Light/Dark mode toggles under Theme::System.
        if (g_app && g_app->popup &&
            g_app->config.Get().theme == spindlr::Theme::System &&
            lParam && _wcsicmp(reinterpret_cast<const wchar_t*>(lParam), L"ImmersiveColorSet") == 0) {
            g_app->popup->SetTheme(spindlr::Theme::System);
        }
        return 0;

    case spindlr::WM_SPINDLR_TRAY: {
        // With NOTIFYICON_VERSION_4, LOWORD(lParam) is the notification event.
        const UINT event = LOWORD(lParam);
        switch (event) {
        case NIN_SELECT:
        case NIN_KEYSELECT:
            if (g_app && g_app->popup) g_app->popup->ShowNearTray(hwnd, true);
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
            if (g_app && g_app->popup) g_app->popup->ShowNearTray(hwnd, false);
            return 0;

        case spindlr::IDM_TRAY_SETTINGS: {
            if (g_app) {
                const auto before = g_app->config.Get();
                spindlr::SettingsDialog dlg(g_app->config);
                dlg.SetThemeChangeCallback([](spindlr::Theme t) {
                    if (g_app && g_app->popup) g_app->popup->SetTheme(t);
                });
                dlg.Show(hwnd, g_app->hInstance);

                // Apply saved theme (also reverts live preview if cancelled).
                if (g_app->popup) {
                    g_app->popup->SetTheme(g_app->config.Get().theme);
                }

                // Immediately reflect flash toggle or interval change.
                const auto& s = g_app->config.Get();
                if (!s.flashEnabled) {
                    UpdateFlashIcon(hwnd, false);
                }
                if (s.notifyEnabled != before.notifyEnabled ||
                    s.notifyThresholdBps != before.notifyThresholdBps ||
                    s.notifyDurationSec != before.notifyDurationSec ||
                    s.sampleIntervalMs != before.sampleIntervalMs) {
                    g_app->notifier->Reset();
                }
                if (s.sampleIntervalMs != before.sampleIntervalMs) {
                    SetTimer(hwnd, kTimerSample,
                             static_cast<UINT>(std::clamp(s.sampleIntervalMs, 250, 10000)),
                             nullptr);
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
        if (wParam != FALSE && g_app && g_app->tray) {
            g_app->tray->Remove();
        }
        return 0;

    case WM_DESTROY:
        KillTimer(hwnd, kTimerSample);
        KillTimer(hwnd, kTimerFlashHold);
        if (g_app && g_app->tray) g_app->tray->Remove();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

HWND CreateHiddenOwnerWindow(HINSTANCE hInstance) {
    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = WndProc;
    wc.hInstance     = hInstance;
    wc.hIcon         = LoadIconW(hInstance, MAKEINTRESOURCEW(IDI_APP_ICON));
    wc.lpszClassName = kWindowClass;
    if (!RegisterClassExW(&wc)) return nullptr;

    // Hidden top-level tool window (NOT HWND_MESSAGE) so it receives
    // HWND_BROADCAST single-instance wake-up, TaskbarCreated, and WM_SETTINGCHANGE.
    return CreateWindowExW(WS_EX_TOOLWINDOW, kWindowClass, kAppName,
                           WS_OVERLAPPED,
                           0, 0, 0, 0,
                           nullptr, nullptr, hInstance, nullptr);
}

} // namespace

int APIENTRY wWinMain(HINSTANCE hInstance, HINSTANCE, LPWSTR, int) {
    g_broadcastMsg      = RegisterWindowMessageW(kBroadcastMsgName);
    g_taskbarCreatedMsg = RegisterWindowMessageW(L"TaskbarCreated");

    // Single-instance guard.
    HANDLE mutex = CreateMutexW(nullptr, TRUE, kSingleMutex);
    if (!mutex || GetLastError() == ERROR_ALREADY_EXISTS) {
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

    HWND ownerWnd = CreateHiddenOwnerWindow(hInstance);
    if (!ownerWnd) {
        ReleaseMutex(mutex);
        CloseHandle(mutex);
        return 1;
    }

    app.counters = std::make_unique<spindlr::DiskCounters>();
    app.counters->Initialize();

    app.popup = std::make_unique<spindlr::PopupWindow>(*app.counters);
    app.popup->Create(hInstance);
    app.popup->SetTheme(app.config.Get().theme);

    // Render procedural tray icons at native taskbar DPI size.
    const int trayIconPx = (std::max)(16, GetSystemMetrics(SM_CXSMICON));
    app.iconIdle   = spindlr::CreateTrayIcon(spindlr::TrayIconStyle::Idle,   trayIconPx);
    app.iconActive = spindlr::CreateTrayIcon(spindlr::TrayIconStyle::Active, trayIconPx);

    app.tray = std::make_unique<spindlr::TrayIcon>();
    app.tray->Add(ownerWnd, app.iconIdle, app.counters->IsInitialized()
        ? L"Spindlr - measuring disk activity" : L"Spindlr - disk data unavailable, retrying");

    app.notifier = std::make_unique<spindlr::Notifier>(
        *app.counters, *app.tray, app.config.Get());

    const UINT sampleMs = static_cast<UINT>(
        std::clamp(app.config.Get().sampleIntervalMs, 250, 10000));
    SetTimer(ownerWnd, kTimerSample, sampleMs, nullptr);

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
