#include "Config.h"

#include <windows.h>
#include <shlobj.h>

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <string>
#include <vector>

#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "advapi32.lib")

namespace spindlr {

namespace {

constexpr wchar_t kSection[]      = L"Spindlr";
constexpr wchar_t kAutorunKey[]   = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kAutorunValue[] = L"Spindlr";

constexpr double kMaxThresholdBps = 1e12; // 1 TB/s upper sanity bound

std::wstring GetExecutablePath() {
    std::vector<wchar_t> buf(MAX_PATH);
    for (;;) {
        DWORD len = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
        if (len == 0) return L"";
        if (len < buf.size() - 1) {
            return std::wstring(buf.data(), len);
        }
        if (buf.size() >= 32768) return L"";
        buf.resize(buf.size() * 2);
    }
}

std::wstring GetExecutableDir() {
    std::wstring exe = GetExecutablePath();
    const size_t slash = exe.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return L"";
    return exe.substr(0, slash);
}

bool FileExists(const std::wstring& path) {
    DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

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

// Read a finite double from INI; returns fallback on missing or malformed text.
double ReadDouble(const wchar_t* key, double fallback, const wchar_t* iniPath) {
    wchar_t buf[64];
    DWORD n = GetPrivateProfileStringW(kSection, key, L"", buf, _countof(buf), iniPath);
    if (n == 0) return fallback;
    wchar_t* end = nullptr;
    double val = wcstod(buf, &end);
    if (end == buf || !std::isfinite(val)) return fallback;
    return val;
}

bool WriteDouble(const wchar_t* key, double value, const wchar_t* iniPath) {
    wchar_t buf[64];
    swprintf_s(buf, L"%.6f", value);
    return WritePrivateProfileStringW(kSection, key, buf, iniPath) != FALSE;
}

bool WriteInt(const wchar_t* key, int value, const wchar_t* iniPath) {
    wchar_t buf[32];
    swprintf_s(buf, L"%d", value);
    return WritePrivateProfileStringW(kSection, key, buf, iniPath) != FALSE;
}

} // namespace

void ClampSettings(Settings& s) {
    if (!std::isfinite(s.flashThresholdBps) || s.flashThresholdBps < 0.0) {
        s.flashThresholdBps = 0.0;
    } else if (s.flashThresholdBps > kMaxThresholdBps) {
        s.flashThresholdBps = kMaxThresholdBps;
    }

    if (!std::isfinite(s.notifyThresholdBps) || s.notifyThresholdBps < 0.0) {
        s.notifyThresholdBps = 0.0;
    } else if (s.notifyThresholdBps > kMaxThresholdBps) {
        s.notifyThresholdBps = kMaxThresholdBps;
    }

    s.notifyDurationSec = std::clamp(s.notifyDurationSec, 1, 600);
    s.notifyCooldownSec = std::clamp(s.notifyCooldownSec, 0, 3600);
    s.sampleIntervalMs  = std::clamp(s.sampleIntervalMs, 250, 10000);

    const int theme = static_cast<int>(s.theme);
    if (theme < static_cast<int>(Theme::System) || theme > static_cast<int>(Theme::Dark)) {
        s.theme = Theme::System;
    }
}

Config::Config(std::wstring iniPathOverride)
    : iniPath_(std::move(iniPathOverride)) {}

void Config::ResolveIniPath() const {
    if (!iniPath_.empty()) return;

    // Portable mode: if "portable.flag" or "config.ini" sits beside the exe,
    // keep settings right next to the executable.
    const std::wstring exeDir = GetExecutableDir();
    if (!exeDir.empty()) {
        const std::wstring portableFlag = exeDir + L"\\portable.flag";
        const std::wstring localIni     = exeDir + L"\\config.ini";
        if (FileExists(portableFlag) || FileExists(localIni)) {
            iniPath_      = localIni;
            portableMode_ = true;
            return;
        }
    }

    const std::wstring dir = GetAppDataDir();
    if (!dir.empty()) {
        iniPath_ = dir + L"\\config.ini";
    }
}

const std::wstring& Config::IniPath() const {
    ResolveIniPath();
    return iniPath_;
}

bool Config::Load() {
    const std::wstring& path = IniPath();
    if (path.empty()) return false;
    const wchar_t* p = path.c_str();

    settings_.flashEnabled       = GetPrivateProfileIntW(kSection, L"FlashEnabled",      settings_.flashEnabled ? 1 : 0,  p) != 0;
    settings_.flashThresholdBps  = ReadDouble(L"FlashThresholdBps",  settings_.flashThresholdBps,  p);
    settings_.notifyEnabled      = GetPrivateProfileIntW(kSection, L"NotifyEnabled",     settings_.notifyEnabled ? 1 : 0, p) != 0;
    settings_.notifyThresholdBps = ReadDouble(L"NotifyThresholdBps", settings_.notifyThresholdBps, p);
    settings_.notifyDurationSec  = GetPrivateProfileIntW(kSection, L"NotifyDurationSec", settings_.notifyDurationSec,     p);
    settings_.notifyCooldownSec  = GetPrivateProfileIntW(kSection, L"NotifyCooldownSec", settings_.notifyCooldownSec,     p);
    settings_.sampleIntervalMs   = GetPrivateProfileIntW(kSection, L"SampleIntervalMs",  settings_.sampleIntervalMs,      p);

    const int theme = GetPrivateProfileIntW(kSection, L"Theme", static_cast<int>(settings_.theme), p);
    settings_.theme = static_cast<Theme>(theme);

    ClampSettings(settings_);
    return true;
}

bool Config::Save() const {
    const std::wstring& path = IniPath();
    if (path.empty()) return false;
    // Stage all keys next to the destination so a failed write cannot
    // leave a partially updated configuration behind.
    const auto slash = path.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return false;
    wchar_t temp[MAX_PATH]{};
    if (!GetTempFileNameW(path.substr(0, slash + 1).c_str(), L"spd", 0, temp)) return false;
    if (!CopyFileW(path.c_str(), temp, FALSE) && GetLastError() != ERROR_FILE_NOT_FOUND) {
        DeleteFileW(temp);
        return false;
    }
    const wchar_t* p = temp;

    Settings clamped = settings_;
    ClampSettings(clamped);

    bool ok = true;
    ok &= WriteInt   (L"FlashEnabled",       clamped.flashEnabled ? 1 : 0,         p);
    ok &= WriteDouble(L"FlashThresholdBps",  clamped.flashThresholdBps,            p);
    ok &= WriteInt   (L"NotifyEnabled",      clamped.notifyEnabled ? 1 : 0,        p);
    ok &= WriteDouble(L"NotifyThresholdBps", clamped.notifyThresholdBps,           p);
    ok &= WriteInt   (L"NotifyDurationSec",  clamped.notifyDurationSec,            p);
    ok &= WriteInt   (L"NotifyCooldownSec",  clamped.notifyCooldownSec,            p);
    ok &= WriteInt   (L"SampleIntervalMs",   clamped.sampleIntervalMs,             p);
    ok &= WritePrivateProfileStringW(kSection, L"Autostart", nullptr, p) != FALSE;
    ok &= WriteInt   (L"Theme",              static_cast<int>(clamped.theme),      p);
    if (ok && MoveFileExW(temp, path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        return true;
    }
    SetFileAttributesW(temp, FILE_ATTRIBUTE_NORMAL);
    DeleteFileW(temp);
    return false;
}

std::optional<bool> Config::QueryAutostart() const {
    DWORD bytes = 0;
    LSTATUS rc = RegGetValueW(HKEY_CURRENT_USER, kAutorunKey, kAutorunValue,
                              RRF_RT_REG_SZ, nullptr, nullptr, &bytes);
    if (rc == ERROR_FILE_NOT_FOUND || rc == ERROR_PATH_NOT_FOUND) return false;
    if (rc != ERROR_SUCCESS || bytes > 65536) return std::nullopt;
    std::vector<wchar_t> value(bytes / sizeof(wchar_t) + 1);
    bytes = static_cast<DWORD>(value.size() * sizeof(wchar_t));
    rc = RegGetValueW(HKEY_CURRENT_USER, kAutorunKey, kAutorunValue, RRF_RT_REG_SZ,
                      nullptr, value.data(), &bytes);
    if (rc != ERROR_SUCCESS) return std::nullopt;
    const auto exe = GetExecutablePath();
    if (exe.empty()) return std::nullopt;
    return !_wcsicmp(value.data(), exe.c_str()) ||
           !_wcsicmp(value.data(), (L"\"" + exe + L"\"").c_str());
}

bool Config::ApplyAutostart(bool enabled) const {
    const auto current = QueryAutostart();
    if (!current) return false;
    if (*current == enabled) return true;

    HKEY key = nullptr;
    LSTATUS rc = RegCreateKeyExW(HKEY_CURRENT_USER, kAutorunKey, 0, nullptr,
                                 REG_OPTION_NON_VOLATILE, KEY_SET_VALUE, nullptr, &key, nullptr);
    if (rc != ERROR_SUCCESS) return false;
    bool ok = true;
    if (enabled) {
        const std::wstring exe = GetExecutablePath();
        if (exe.empty()) {
            RegCloseKey(key);
            return false;
        }

        // Quote in case the path contains spaces.
        std::wstring quoted;
        quoted.reserve(exe.size() + 2);
        quoted += L'"';
        quoted += exe;
        quoted += L'"';

        rc = RegSetValueExW(key, kAutorunValue, 0, REG_SZ,
                            reinterpret_cast<const BYTE*>(quoted.c_str()),
                            static_cast<DWORD>((quoted.size() + 1) * sizeof(wchar_t)));
        ok = (rc == ERROR_SUCCESS);
    } else {
        rc = RegDeleteValueW(key, kAutorunValue);
        ok = (rc == ERROR_SUCCESS || rc == ERROR_FILE_NOT_FOUND);
    }
    RegCloseKey(key);
    return ok && QueryAutostart() == enabled;
}

} // namespace spindlr
