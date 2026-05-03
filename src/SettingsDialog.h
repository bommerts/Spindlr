#pragma once

// Modal settings dialog. Implementation deferred to Phase 6.

#include <windows.h>

namespace spindlr {

class Config;

class SettingsDialog {
public:
    explicit SettingsDialog(Config& config);

    INT_PTR Show(HWND parent, HINSTANCE hInstance);

private:
    Config& config_;
};

} // namespace spindlr
