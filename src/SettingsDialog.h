#pragma once

// Modal settings dialog.

#include <functional>
#include <windows.h>

#include "Config.h"

namespace spindlr {

class SettingsDialog {
public:
    explicit SettingsDialog(Config& config);

    // Optional: invoked while the dialog is open whenever the user picks a
    // different value in the Theme combobox, so the rest of the app can
    // live-update its UI to match. The change is also persisted via Config
    // when the user accepts (clicks OK).
    void SetThemeChangeCallback(std::function<void(Theme)> cb);

    // If a Settings dialog is already open, brings it to the foreground and returns 0.
    INT_PTR Show(HWND parent, HINSTANCE hInstance);

private:
    Config& config_;
    std::function<void(Theme)> themeChangeCb_;
};

} // namespace spindlr
