#include "SettingsDialog.h"

#include "Config.h"

namespace spindlr {

SettingsDialog::SettingsDialog(Config& config) : config_(config) {}

INT_PTR SettingsDialog::Show(HWND /*parent*/, HINSTANCE /*hInstance*/) {
    // Phase 6: DialogBoxParam against IDD_SETTINGS in spindlr.rc.
    return 0;
}

} // namespace spindlr
