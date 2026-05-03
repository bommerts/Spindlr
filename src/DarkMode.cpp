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
constexpr DWORD kDwmaImmersiveDark      = 20;
constexpr DWORD kDwmaImmersiveDarkLegacy = 19;

ThemeBrushes MakeBrushes(bool dark) {
    ThemeBrushes t{};
    if (dark) {
        t.bgColor    = RGB(32,  32,  32);
        t.ctlBgColor = RGB(45,  45,  48);
        t.fg         = RGB(240, 240, 240);
        t.subFg      = RGB(170, 170, 170);
        t.border     = RGB(80,  80,  80);
        t.accent     = RGB(0,   120, 215);
    } else {
        t.bgColor    = GetSysColor(COLOR_BTNFACE);
        t.ctlBgColor = GetSysColor(COLOR_WINDOW);
        t.fg         = GetSysColor(COLOR_BTNTEXT);
        t.subFg      = RGB(95,  95,  95);
        t.border     = RGB(173, 173, 173);
        t.accent     = RGB(0,   120, 215);
    }
    t.bg    = CreateSolidBrush(t.bgColor);
    t.ctlBg = CreateSolidBrush(t.ctlBgColor);
    return t;
}

} // namespace

bool IsSystemDark() {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                      0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) {
        return false;
    }
    DWORD value = 1;
    DWORD size  = sizeof(value);
    DWORD type  = 0;
    LSTATUS rc = RegQueryValueExW(key, L"AppsUseLightTheme", nullptr, &type,
                                  reinterpret_cast<BYTE*>(&value), &size);
    RegCloseKey(key);
    if (rc != ERROR_SUCCESS || type != REG_DWORD) return false;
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
    // Built once on first use, kept for process lifetime. The OS reclaims
    // GDI handles at process exit, so no destructor is needed.
    static ThemeBrushes light = MakeBrushes(false);
    static ThemeBrushes dark_ = MakeBrushes(true);
    return dark ? dark_ : light;
}

} // namespace spindlr
