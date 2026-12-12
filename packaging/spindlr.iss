; Inno Setup 6 installer script for Spindlr
; Build via: packaging\package.ps1 (or ISCC.exe /DAppVersion=0.2.1 packaging\spindlr.iss)

#ifndef AppVersion
  #define AppVersion "0.2.1"
#endif

[Setup]
AppId={{B4A8D3C2-9E41-4F7A-9C2E-6E1F8A2B5D30}
AppName=Spindlr
AppVersion={#AppVersion}
AppVerName=Spindlr {#AppVersion}
AppPublisher=Joe Farrell
AppPublisherURL=https://github.com/bommerts/Spindlr
AppSupportURL=https://github.com/bommerts/Spindlr/issues
AppUpdatesURL=https://github.com/bommerts/Spindlr/releases
DefaultDirName={autopf}\Spindlr
DefaultGroupName=Spindlr
AllowNoIcons=yes
LicenseFile=..\LICENSE
SetupIconFile=..\res\icons\spindlr.ico
UninstallDisplayIcon={app}\spindlr.exe
UninstallDisplayName=Spindlr
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
AppMutex=Local\Spindlr.SingleInstance.Mutex
CloseApplications=yes
OutputDir=..\dist
OutputBaseFilename=Spindlr-{#AppVersion}-x64-Setup
VersionInfoVersion={#AppVersion}.0
VersionInfoProductName=Spindlr
VersionInfoDescription=Spindlr Installer

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "autostart"; Description: "Start Spindlr automatically when I sign in"; GroupDescription: "Startup:"
Name: "desktopicon"; Description: "Create a &desktop shortcut"; GroupDescription: "Additional shortcuts:"; Flags: unchecked

[Files]
Source: "..\build\msvc-x64-release\Release\spindlr.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\LICENSE"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\README.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\docs\screenshot.png"; DestDir: "{app}\docs"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\Spindlr"; Filename: "{app}\spindlr.exe"
Name: "{autodesktop}\Spindlr"; Filename: "{app}\spindlr.exe"; Tasks: desktopicon

[Registry]
; Create HKCU Run value if the user chose autostart.
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "Spindlr"; ValueData: """{app}\spindlr.exe"""; Flags: uninsdeletevalue; Tasks: autostart
; Ensure uninstall removes the HKCU Run value even if enabled later in Settings.
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueName: "Spindlr"; Flags: dontcreatekey uninsdeletevalue

[Run]
Filename: "{app}\spindlr.exe"; Description: "Launch Spindlr"; Flags: nowait postinstall skipifsilent
