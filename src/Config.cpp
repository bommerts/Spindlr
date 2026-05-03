#include "Config.h"

#include <windows.h>
#include <shlobj.h>

#include <cwchar>
#include <string>

#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "advapi32.lib")

namespace spindlr {

namespace {

constexpr wchar_t kSection[]      = L"Spindlr";
constexpr wchar_t kAutorunKey[]   = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kAutorunValue[] = L"Spindlr";

std::wstring GetAppDataDir() {
    PWSTR roaming = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &roaming))) {
        return L"";
    }
    std::wstring dir = roaming;
    CoTaskMemFree(roaming);
    dir += L"\\Spindlr";
    SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr); // ignore "already exists"
    return dir;
}

// Read a double from INI by going through a string buffer.
double ReadDouble(const wchar_t* key, double fallback, const wchar_t* iniPath) {
    wchar_t buf[64];
    DWORD n = GetPrivateProfileStringW(kSection, key, L"", buf, _countof(buf), iniPath);
    if (n == 0) return fallback;
    return _wtof(buf);
}

void WriteDouble(const wchar_t* key, double value, const wchar_t* iniPath) {
    wchar_t buf[64];
    swprintf_s(buf, L"%.6f", value);
    WritePrivateProfileStringW(kSection, key, buf, iniPath);
}

void WriteInt(const wchar_t* key, int value, const wchar_t* iniPath) {
    wchar_t buf[32];
    swprintf_s(buf, L"%d", value);
    WritePrivateProfileStringW(kSection, key, buf, iniPath);
}

} // namespace

std::wstring Config::IniPath() const {
    std::wstring dir = GetAppDataDir();
    if (dir.empty()) return L"";
    return dir + L"\\config.ini";
}

bool Config::Load() {
    const std::wstring path = IniPath();
    if (path.empty()) return false;
    const wchar_t* p = path.c_str();

    settings_.flashEnabled       = GetPrivateProfileIntW(kSection, L"FlashEnabled",      settings_.flashEnabled       ? 1 : 0, p) != 0;
    settings_.flashThresholdBps  = ReadDouble(L"FlashThresholdBps", settings_.flashThresholdBps, p);
    settings_.notifyEnabled      = GetPrivateProfileIntW(kSection, L"NotifyEnabled",     settings_.notifyEnabled      ? 1 : 0, p) != 0;
    settings_.notifyThresholdBps = ReadDouble(L"NotifyThresholdBps", settings_.notifyThresholdBps, p);
    settings_.notifyDurationSec  = GetPrivateProfileIntW(kSection, L"NotifyDurationSec", settings_.notifyDurationSec, p);
    settings_.notifyCooldownSec  = GetPrivateProfileIntW(kSection, L"NotifyCooldownSec", settings_.notifyCooldownSec, p);
    settings_.sampleIntervalMs   = GetPrivateProfileIntW(kSection, L"SampleIntervalMs",  settings_.sampleIntervalMs,  p);
    settings_.autostart          = GetPrivateProfileIntW(kSection, L"Autostart",         settings_.autostart          ? 1 : 0, p) != 0;

    // Theme: clamp to known enum values.
    int theme = GetPrivateProfileIntW(kSection, L"Theme", static_cast<int>(settings_.theme), p);
    if (theme < static_cast<int>(Theme::System) || theme > static_cast<int>(Theme::Dark)) {
        theme = static_cast<int>(Theme::System);
    }
    settings_.theme = static_cast<Theme>(theme);
    return true;
}

bool Config::Save() const {
    const std::wstring path = IniPath();
    if (path.empty()) return false;
    const wchar_t* p = path.c_str();

    WriteInt   (L"FlashEnabled",      settings_.flashEnabled ? 1 : 0,         p);
    WriteDouble(L"FlashThresholdBps", settings_.flashThresholdBps,            p);
    WriteInt   (L"NotifyEnabled",     settings_.notifyEnabled ? 1 : 0,        p);
    WriteDouble(L"NotifyThresholdBps", settings_.notifyThresholdBps,          p);
    WriteInt   (L"NotifyDurationSec", settings_.notifyDurationSec,            p);
    WriteInt   (L"NotifyCooldownSec", settings_.notifyCooldownSec,            p);
    WriteInt   (L"SampleIntervalMs",  settings_.sampleIntervalMs,             p);
    WriteInt   (L"Autostart",         settings_.autostart ? 1 : 0,            p);
    WriteInt   (L"Theme",             static_cast<int>(settings_.theme),      p);
    return true;
}

bool Config::ApplyAutostart(bool enabled) const {
    HKEY key = nullptr;
    LSTATUS rc = RegOpenKeyExW(HKEY_CURRENT_USER, kAutorunKey, 0, KEY_SET_VALUE, &key);
    if (rc != ERROR_SUCCESS) return false;

    bool ok = true;
    if (enabled) {
        wchar_t exe[MAX_PATH];
        DWORD len = GetModuleFileNameW(nullptr, exe, MAX_PATH);
        if (len == 0 || len >= MAX_PATH) { RegCloseKey(key); return false; }

        // Quote in case the path contains spaces.
        std::wstring quoted = L"\"";
        quoted += exe;
        quoted += L"\"";

        rc = RegSetValueExW(key, kAutorunValue, 0, REG_SZ,
                            reinterpret_cast<const BYTE*>(quoted.c_str()),
                            static_cast<DWORD>((quoted.size() + 1) * sizeof(wchar_t)));
        ok = (rc == ERROR_SUCCESS);
    } else {
        rc = RegDeleteValueW(key, kAutorunValue);
        ok = (rc == ERROR_SUCCESS || rc == ERROR_FILE_NOT_FOUND);
    }
    RegCloseKey(key);
    return ok;
}

} // namespace spindlr
