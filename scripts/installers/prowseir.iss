; PROWSEIR Windows GUI Install Wizard (Inno Setup 6)
; Creator: Roman A. S. Arco (by roman a. s. arco)
; Build via:
;   iscc /DAppName="Prowseir Base" /DAppVersion="1.0.0" /DAppExe="prowseir-base.exe" \
;        /DAppId="{{A1B2C3D4-1001-4B5C-8D9E-000000000001}}" \
;        /DSourceDir="dist\prowseir-base-windows-x64" \
;        /DOutputName="Prowseir-Base-Setup-x64" \
;        scripts\installers\prowseir.iss

#ifndef AppName
  #define AppName "HOR EYE US"
#endif
#ifndef AppVersion
  #define AppVersion "2.0.0"
#endif
#ifndef AppExe
  #define AppExe "prowseir-launcher.exe"
#endif
#ifndef AppId
  #define AppId "{{A1B2C3D4-1001-4B5C-8D9E-000000000001}}"
#endif
#ifndef SourceDir
  #define SourceDir "dist\prowseir-base-windows-x64"
#endif
#ifndef OutputName
  #define OutputName "Prowseir-Base-Setup-x64"
#endif

[Setup]
AppId={#AppId}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher=Roman A. S. Arco (by roman a. s. arco)
AppPublisherURL=https://prowseir.prowseir.workers.dev
AppSupportURL=https://prowseir.prowseir.workers.dev
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
LicenseFile={#SourceDir}\LICENSE
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
OutputDir=dist\installers
OutputBaseFilename={#OutputName}
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
UninstallDisplayName={#AppName} (by roman a. s. arco)
DisableWelcomePage=no

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "Create a &Desktop shortcut"; GroupDescription: "Additional shortcuts:"
Name: "startmenuicon"; Description: "Create a &Start Menu shortcut"; GroupDescription: "Additional shortcuts:"; Flags: checkedonce

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\{#AppName}"; Filename: "{app}\{#AppExe}"; WorkingDir: "{app}"; Tasks: startmenuicon
Name: "{group}\Uninstall {#AppName}"; Filename: "{uninstallexe}"; Tasks: startmenuicon
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExe}"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#AppExe}"; Description: "Launch {#AppName}"; Flags: nowait postinstall skipifsilent
