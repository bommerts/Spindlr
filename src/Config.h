#pragma once

// INI-backed configuration stored in %APPDATA%\Spindlr\config.ini (or beside
// spindlr.exe when running in portable mode), plus an autostart toggle in
// HKCU\Software\Microsoft\Windows\CurrentVersion\Run.

#include <optional>
#include <string>

namespace spindlr {

// User-facing appearance preference. Resolved to a concrete light/dark choice
// at paint time via spindlr::ResolveDark(); System reads the current Windows
// "Apps use light theme" setting from HKCU.
enum class Theme : int {
    System = 0,
    Light  = 1,
    Dark   = 2,
};

struct Settings {
    // Flash
    bool   flashEnabled        = true;
    double flashThresholdBps   = 0.0;                 // 0 == any activity
    // Notifications
    bool   notifyEnabled       = true;
    double notifyThresholdBps  = 100.0 * 1024 * 1024; // 100 MB/s
    int    notifyDurationSec   = 10;
    int    notifyCooldownSec   = 60;
    // General
    int    sampleIntervalMs    = 1000;
    Theme  theme               = Theme::System;
};

// Clamp all settings fields to valid, bounded ranges.
void ClampSettings(Settings& s);

class Config {
public:
    Config() = default;
    explicit Config(std::wstring iniPathOverride);

    bool Load();
    bool Save() const;

    bool ApplyAutostart(bool enabled) const;
    // No value means Windows could not report the current registration.
    std::optional<bool> QueryAutostart() const;

    Settings& Get()                   { return settings_; }
    const Settings& Get() const       { return settings_; }
    const std::wstring& IniPath() const;
    bool IsPortableMode() const       { return portableMode_; }

private:
    void ResolveIniPath() const;

    Settings             settings_;
    mutable std::wstring iniPath_;
    mutable bool         portableMode_ = false;
};

} // namespace spindlr
