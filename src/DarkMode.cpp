#include "DarkMode.h"

#include <dwmapi.h>
#include <uxtheme.h>

#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "uxtheme.lib")

namespace spindlr {

namespace {

// DWMWA_USE_IMMERSIVE_DARK_MODE moved between attribute IDs during Win10's
// life: 19 on early 1809+ builds, 20 from 20H1 onward. Try the modern value
// first and fall back to the legacy one.
constexpr DWORD kDwmaImmersiveDark       = 20;
constexpr DWORD kDwmaImmersiveDarkLegacy = 19;

struct OwnedThemeBrushes {
    ThemeBrushes brushes{};

    explicit OwnedThemeBrushes(bool dark) {
        if (dark) {
            brushes.bgColor    = RGB(32,  32,  32);
            brushes.ctlBgColor = RGB(45,  45,  48);
            brushes.fg         = RGB(240, 240, 240);
            brushes.subFg      = RGB(170, 170, 170);
            brushes.border     = RGB(80,  80,  80);
            brushes.accent     = RGB(0,   120, 215);
        } else {
            brushes.bgColor    = GetSysColor(COLOR_BTNFACE);
            brushes.ctlBgColor = GetSysColor(COLOR_WINDOW);
            brushes.fg         = GetSysColor(COLOR_BTNTEXT);
            brushes.subFg      = RGB(95,  95,  95);
            brushes.border     = RGB(173, 173, 173);
            brushes.accent     = RGB(0,   120, 215);
        }
        brushes.bg    = CreateSolidBrush(brushes.bgColor);
        brushes.ctlBg = CreateSolidBrush(brushes.ctlBgColor);
    }

    ~OwnedThemeBrushes() {
        if (brushes.bg)    DeleteObject(brushes.bg);
        if (brushes.ctlBg) DeleteObject(brushes.ctlBg);
    }

    OwnedThemeBrushes(const OwnedThemeBrushes&) = delete;
    OwnedThemeBrushes& operator=(const OwnedThemeBrushes&) = delete;
};

} // namespace

bool IsSystemDark() {
    DWORD value = 1;
    DWORD size  = sizeof(value);
    LSTATUS rc = RegGetValueW(
        HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"AppsUseLightTheme",
        RRF_RT_REG_DWORD,
        nullptr,
        &value,
        &size);
    if (rc != ERROR_SUCCESS) return false;
    return value == 0;
}

bool ResolveDark(Theme theme) {
    switch (theme) {
    case Theme::Dark:   return true;
    case Theme::Light:  return false;
    case Theme::System: default: return IsSystemDark();
    }
}

void EnableDarkTitleBar(HWND hwnd, bool dark) {
    if (!hwnd) return;
    BOOL flag = dark ? TRUE : FALSE;
    if (FAILED(DwmSetWindowAttribute(hwnd, kDwmaImmersiveDark, &flag, sizeof(flag)))) {
        DwmSetWindowAttribute(hwnd, kDwmaImmersiveDarkLegacy, &flag, sizeof(flag));
    }
}

void ApplyDarkExplorerTheme(HWND hwnd, bool dark) {
    if (!hwnd) return;
    SetWindowTheme(hwnd, dark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
}

const ThemeBrushes& GetThemeBrushes(bool dark) {
    static const OwnedThemeBrushes light(false);
    static const OwnedThemeBrushes darkTheme(true);
    return dark ? darkTheme.brushes : light.brushes;
}

} // namespace spindlr
