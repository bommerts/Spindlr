#pragma once

// INI-backed configuration in %APPDATA%\Spindlr\config.ini, plus an autostart
// toggle in HKCU\Software\Microsoft\Windows\CurrentVersion\Run.
// Implementation deferred to Phase 6.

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
    double flashThresholdBps   = 0.0;       // 0 == any activity
    // Notifications
    bool   notifyEnabled       = true;
    double notifyThresholdBps  = 100.0 * 1024 * 1024; // 100 MB/s
    int    notifyDurationSec   = 10;
    int    notifyCooldownSec   = 60;
    // General
    int    sampleIntervalMs    = 1000;
    bool   autostart           = false;
    Theme  theme               = Theme::System;
};

class Config {
public:
    bool Load();
    bool Save() const;

    bool ApplyAutostart(bool enabled) const;

    Settings& Get()                   { return settings_; }
    const Settings& Get() const       { return settings_; }

private:
    Settings settings_;
    std::wstring IniPath() const;
};

} // namespace spindlr
