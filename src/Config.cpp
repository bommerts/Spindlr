#include "Config.h"

namespace spindlr {

bool Config::Load() {
    // Phase 6: GetPrivateProfile* from %APPDATA%\Spindlr\config.ini.
    return true;
}

bool Config::Save() const {
    // Phase 6: WritePrivateProfile* and SHCreateDirectoryExW.
    return true;
}

bool Config::ApplyAutostart(bool /*enabled*/) const {
    // Phase 6: write/delete HKCU\Software\Microsoft\Windows\CurrentVersion\Run\Spindlr.
    return true;
}

std::wstring Config::IniPath() const {
    // Phase 6: SHGetKnownFolderPath(FOLDERID_RoamingAppData) + L"\\Spindlr\\config.ini".
    return L"";
}

} // namespace spindlr
