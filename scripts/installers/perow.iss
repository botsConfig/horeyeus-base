; PEROW Windows GUI Install Wizard (Inno Setup 6)
; Creator: Roman A. S. Arco (by roman a. s. arco)
; Build via:
;   iscc /DAppName="PEROW" /DAppVersion="1.0.0" /DAppExe="perow-launcher.exe" \
;        /DAppId="{{A1B2C3D4-1001-4B5C-8D9E-000000000001}}" \
;        /DSourceDir="dist\perow-windows-x64" \
;        /DOutputName="PEROW-Setup-x64" \
;        scripts\installers\perow.iss
; The AppId never changes: it is what makes this setup replace a copy installed under an earlier name.

#ifndef AppName
  #define AppName "PEROW"
#endif
#ifndef AppVersion
  #define AppVersion "2.8.1"
#endif
#ifndef AppExe
  #define AppExe "perow-launcher.exe"
#endif
#ifndef AppId
  #define AppId "{{A1B2C3D4-1001-4B5C-8D9E-000000000001}}"
#endif
#ifndef SourceDir
  #define SourceDir "dist\perow-windows-x64"
#endif
#ifndef OutputName
  #define OutputName "PEROW-Setup-x64"
#endif

[Setup]
AppId={#AppId}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher=Roman A. S. Arco (by roman a. s. arco)
AppPublisherURL=https://horeyeus.com
AppSupportURL=https://horeyeus.com
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
; An upgrade moves to the Start-menu group of the current name; the old group is cleared below.
UsePreviousGroup=no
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

[InstallDelete]
; An upgrade from a copy installed under an earlier name leaves no old program or shortcut behind.
; Setup also closes programs that hold these files open. (horeyeus-udp.exe is the chat helper's name and stays.)
Type: files; Name: "{app}\horeyeus-base.exe"
Type: files; Name: "{app}\horeyeus-launcher.exe"
Type: files; Name: "{app}\prowseir-base.exe"
Type: files; Name: "{app}\prowseir-launcher.exe"
Type: files; Name: "{app}\assets\horeyeus*"
Type: files; Name: "{app}\assets\prowseir*"
; Earlier upgrades kept the first Start-menu group, so a group can hold shortcuts of a later name. A group
; folder is removed only when nothing else is in it.
Type: files; Name: "{autoprograms}\Prowseir\*Prowseir*.lnk"
Type: dirifempty; Name: "{autoprograms}\Prowseir"
Type: files; Name: "{autoprograms}\HOR EYE US\*HOR EYE US*.lnk"
Type: files; Name: "{autoprograms}\HOR EYE US\*Prowseir*.lnk"
Type: dirifempty; Name: "{autoprograms}\HOR EYE US"
Type: files; Name: "{autoprograms}\Prowseir Base\*Prowseir*.lnk"
Type: files; Name: "{autoprograms}\Prowseir Base\*HOR EYE US*.lnk"
Type: dirifempty; Name: "{autoprograms}\Prowseir Base"
Type: files; Name: "{autodesktop}\Prowseir.lnk"
Type: files; Name: "{autodesktop}\HOR EYE US.lnk"
Type: files; Name: "{autodesktop}\Prowseir Base.lnk"

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\{#AppName}"; Filename: "{app}\{#AppExe}"; WorkingDir: "{app}"; Tasks: startmenuicon
Name: "{group}\Uninstall {#AppName}"; Filename: "{uninstallexe}"; Tasks: startmenuicon
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExe}"; WorkingDir: "{app}"; Tasks: desktopicon

[Registry]
; Default-browser registration (Windows Settings -> Default apps lists PEROW; links and .htm/.html files open in it).
; HKA is HKLM for an all-users install and HKCU for the default per-user install (PrivilegesRequired=lowest).
; The launcher passes the URL or file argument on to the browser. uninsdeletekey removes everything on uninstall.
Root: HKA; Subkey: "Software\Clients\StartMenuInternet\PEROW"; ValueType: string; ValueName: ""; ValueData: "{#AppName}"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Clients\StartMenuInternet\PEROW\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\{#AppExe},0"
Root: HKA; Subkey: "Software\Clients\StartMenuInternet\PEROW\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#AppExe}"""
Root: HKA; Subkey: "Software\Clients\StartMenuInternet\PEROW\Capabilities"; ValueType: string; ValueName: "ApplicationName"; ValueData: "{#AppName}"
Root: HKA; Subkey: "Software\Clients\StartMenuInternet\PEROW\Capabilities"; ValueType: string; ValueName: "ApplicationDescription"; ValueData: "PEROW - a fast, private, lightweight web browser"
Root: HKA; Subkey: "Software\Clients\StartMenuInternet\PEROW\Capabilities"; ValueType: string; ValueName: "ApplicationIcon"; ValueData: "{app}\{#AppExe},0"
Root: HKA; Subkey: "Software\Clients\StartMenuInternet\PEROW\Capabilities\URLAssociations"; ValueType: string; ValueName: "http"; ValueData: "PerowHTML"
Root: HKA; Subkey: "Software\Clients\StartMenuInternet\PEROW\Capabilities\URLAssociations"; ValueType: string; ValueName: "https"; ValueData: "PerowHTML"
Root: HKA; Subkey: "Software\Clients\StartMenuInternet\PEROW\Capabilities\FileAssociations"; ValueType: string; ValueName: ".htm"; ValueData: "PerowHTML"
Root: HKA; Subkey: "Software\Clients\StartMenuInternet\PEROW\Capabilities\FileAssociations"; ValueType: string; ValueName: ".html"; ValueData: "PerowHTML"
Root: HKA; Subkey: "Software\RegisteredApplications"; ValueType: string; ValueName: "PEROW"; ValueData: "Software\Clients\StartMenuInternet\PEROW\Capabilities"; Flags: uninsdeletevalue
Root: HKA; Subkey: "Software\Classes\PerowHTML"; ValueType: string; ValueName: ""; ValueData: "PEROW HTML Document"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\PerowHTML\Application"; ValueType: string; ValueName: "ApplicationName"; ValueData: "{#AppName}"
Root: HKA; Subkey: "Software\Classes\PerowHTML\Application"; ValueType: string; ValueName: "ApplicationIcon"; ValueData: "{app}\{#AppExe},0"
Root: HKA; Subkey: "Software\Classes\PerowHTML\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\{#AppExe},0"
Root: HKA; Subkey: "Software\Classes\PerowHTML\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#AppExe}"" ""%1"""

; The registration under the earlier name goes, so Default apps lists the browser once.
Root: HKA; Subkey: "Software\Clients\StartMenuInternet\Prowseir"; ValueType: none; Flags: deletekey dontcreatekey
Root: HKA; Subkey: "Software\Classes\ProwseirHTML"; ValueType: none; Flags: deletekey dontcreatekey
Root: HKA; Subkey: "Software\RegisteredApplications"; ValueType: none; ValueName: "Prowseir"; Flags: deletevalue dontcreatekey

[Run]
Filename: "{app}\{#AppExe}"; Description: "Launch {#AppName}"; Flags: nowait postinstall skipifsilent
; The updater runs this setup silently with /CLOSEAPPLICATIONS, which closes the launcher that
; started it, so the setup opens the browser again. --no-update: never start a second update here.
Filename: "{app}\{#AppExe}"; Parameters: "--no-update"; Flags: nowait runasoriginaluser; Check: IsUpdateRun

[Code]
// ---- Reskin choice (hand-off file <data dir>\reskins.seed, read once by the browser) ----
// Silent installs: /RESKINS=<csv> /RESKINACTIVE=<id> [/RESKINVOTE]. No params + silent = nothing written;
// the browser's first-run chooser asks instead. Ids: classic atrium darkroom walnut switchyard lagoon
// (the ids of 2.2.5 and older are still accepted and pick the replacement).
// ---- Interface language (first choice; hand-off file <data dir>\language.seed, read once by the browser) ----
// Silent installs: /LANG=en|fr|de|ru|es|zh. English (US) is the default. Changeable later in Settings.
var
  LangPage: TInputOptionWizardPage;
  CmdLang: String;
  ReskinPage, ReskinUsePage, ReskinVotePage: TInputOptionWizardPage;
  CmdReskins, CmdReskinActive: String;
  CmdReskinVote, CmdReskinGiven: Boolean;

function ReskinId(I: Integer): String;
begin
  case I of
    0: Result := 'classic';
    1: Result := 'atrium';
    2: Result := 'darkroom';
    3: Result := 'walnut';
    4: Result := 'switchyard';
    5: Result := 'lagoon';
  else
    Result := '';
  end;
end;

// Ids used up to 2.2.5; each one picks the reskin that replaced it.
function OldReskinId(I: Integer): String;
begin
  case I of
    1: Result := 'terracotta';
    2: Result := 'ultraviolet';
    3: Result := 'sage';
    4: Result := 'avionics';
    5: Result := 'abyss';
  else
    Result := '';
  end;
end;

function LangId(I: Integer): String;
begin
  case I of
    0: Result := 'en';
    1: Result := 'fr';
    2: Result := 'de';
    3: Result := 'ru';
    4: Result := 'es';
    5: Result := 'zh';
  else
    Result := 'en';
  end;
end;

function LangLabel(I: Integer): String;
begin
  case I of
    0: Result := 'English (US) - default';
    1: Result := 'Francais (French)';
    2: Result := 'Deutsch (German)';
    3: Result := 'Russkiy (Russian)';
    4: Result := 'Espanol (Spanish)';
    5: Result := 'Zhongwen (Simplified Chinese)';
  else
    Result := '';
  end;
end;

function ReskinBlurb(I: Integer): String;
begin
  case I of
    0: Result := 'Original - the current shipping layout (always installed)';
    1: Result := 'Green Atrium - pale paper and bottle green, underlined tabs, tile start page';
    2: Result := 'Silver Darkroom - black and silver, tabs inside the toolbar row';
    3: Result := 'Walnut and Moss - warm wood and moss, folder tabs along the bottom';
    4: Result := 'Switchyard - steel and signal orange, compact bracket tabs';
    5: Result := 'Sandbar Lagoon - petrol and sand, vertical tab sidebar';
  else
    Result := '';
  end;
end;

function ReskinListed(const Csv, Id: String): Boolean;
begin
  Result := Pos(',' + Id + ',', ',' + Lowercase(Csv) + ',') > 0;
end;

function ReskinParam(const Name: String): String;
var
  I: Integer;
  P, Prefix: String;
begin
  Result := '';
  Prefix := '/' + Uppercase(Name) + '=';
  for I := 1 to ParamCount do
  begin
    P := ParamStr(I);
    if Pos(Prefix, Uppercase(P)) = 1 then
      Result := Copy(P, Length(Prefix) + 1, MaxInt);
  end;
end;

function ReskinFlag(const Name: String): Boolean;
var
  I: Integer;
begin
  Result := False;
  for I := 1 to ParamCount do
    if Uppercase(ParamStr(I)) = '/' + Uppercase(Name) then
      Result := True;
end;

function IsUpdateRun: Boolean;
begin
  Result := WizardSilent and ReskinFlag('CLOSEAPPLICATIONS');
end;

procedure InitializeWizard;
var
  I: Integer;
begin
  CmdLang := Lowercase(ReskinParam('LANG'));
  LangPage := CreateInputOptionPage(wpWelcome, 'Language',
    'Which language should PEROW use for its own pages?',
    'This sets the language of the start page, Settings and the other built-in pages. Websites are not translated. You can change it any time in Settings.',
    True, False);
  for I := 0 to 5 do
    LangPage.Add(LangLabel(I));
  LangPage.Values[0] := True;

  CmdReskins := ReskinParam('RESKINS');
  CmdReskinActive := Lowercase(ReskinParam('RESKINACTIVE'));
  CmdReskinVote := ReskinFlag('RESKINVOTE');
  CmdReskinGiven := (CmdReskins <> '') or (CmdReskinActive <> '') or CmdReskinVote;

  ReskinPage := CreateInputOptionPage(wpSelectTasks, 'Reskins',
    'Which looks should be installed?',
    'Original is always installed. Tick any others you want to be able to switch to in Settings.',
    False, False);
  for I := 0 to 5 do
    ReskinPage.Add(ReskinBlurb(I));
  ReskinPage.Values[0] := True;
  ReskinPage.CheckListBox.ItemEnabled[0] := False;

  ReskinUsePage := CreateInputOptionPage(ReskinPage.ID, 'Reskins',
    'Which one should be used now?',
    'Only the reskins you picked can be chosen. You can switch any time in Settings.',
    True, False);
  for I := 0 to 5 do
    ReskinUsePage.Add(ReskinBlurb(I));
  ReskinUsePage.Values[0] := True;

  ReskinVotePage := CreateInputOptionPage(ReskinUsePage.ID, 'Reskins',
    'Anonymous vote (optional)',
    'Nothing is sent unless you tick this box and later press the vote button in the browser.',
    False, False);
  ReskinVotePage.Add('Count my picks as an anonymous vote');
  ReskinVotePage.Values[0] := False;
end;

procedure CurPageChanged(CurPageID: Integer);
var
  I: Integer;
  Any: Boolean;
begin
  if CurPageID = ReskinUsePage.ID then
  begin
    for I := 0 to 5 do
    begin
      ReskinUsePage.CheckListBox.ItemEnabled[I] := ReskinPage.Values[I];
      if (not ReskinPage.Values[I]) and ReskinUsePage.Values[I] then
        ReskinUsePage.Values[I] := False;
    end;
    Any := False;
    for I := 0 to 5 do
      if ReskinUsePage.Values[I] then Any := True;
    if not Any then ReskinUsePage.Values[0] := True;
  end;
end;

function ShouldSkipPage(PageID: Integer): Boolean;
begin
  Result := False;
  if PageID = LangPage.ID then
    Result := WizardSilent or (CmdLang <> '');
  if (PageID = ReskinPage.ID) or (PageID = ReskinUsePage.ID) or (PageID = ReskinVotePage.ID) then
    Result := WizardSilent or CmdReskinGiven;
end;

procedure WriteReskinSeed;
var
  I: Integer;
  Installed, Active, Dir, Base: String;
  Vote: Boolean;
begin
  Installed := 'classic';
  Active := 'classic';
  Vote := False;
  if CmdReskinGiven then
  begin
    for I := 1 to 5 do
    begin
      if ReskinListed(CmdReskins, ReskinId(I)) or ReskinListed(CmdReskins, OldReskinId(I)) then
        Installed := Installed + ',' + ReskinId(I);
      if CmdReskinActive = OldReskinId(I) then
        CmdReskinActive := ReskinId(I);
    end;
    if ReskinListed(Installed, CmdReskinActive) then
      Active := CmdReskinActive;
    Vote := CmdReskinVote;
  end
  else if WizardSilent then
    Exit
  else
  begin
    for I := 1 to 5 do
      if ReskinPage.Values[I] then
        Installed := Installed + ',' + ReskinId(I);
    for I := 0 to 5 do
      if ReskinUsePage.Values[I] and ReskinPage.Values[I] then
        Active := ReskinId(I);
    Vote := ReskinVotePage.Values[0];
  end;

  // Same folder as horeyeus::platform::user_data_dir("perow") on Windows. Only seed files are written here: the
  // browser still moves the data of an earlier name in beside them at its first start.
  Base := GetEnv('LOCALAPPDATA');
  if Base <> '' then
    Dir := AddBackslash(Base) + 'perow'
  else
  begin
    Base := GetEnv('USERPROFILE');
    if Base = '' then Exit;
    Dir := AddBackslash(Base) + '.perow';
  end;
  if not ForceDirectories(Dir) then Exit;
  if Vote then
    SaveStringToFile(AddBackslash(Dir) + 'reskins.seed', 'installed=' + Installed + #10 + 'active=' + Active + #10 + 'vote=1' + #10, False)
  else
    SaveStringToFile(AddBackslash(Dir) + 'reskins.seed', 'installed=' + Installed + #10 + 'active=' + Active + #10 + 'vote=0' + #10, False);
end;

procedure WriteLanguageSeed;
var
  I: Integer;
  Lang, Dir, Base: String;
begin
  Lang := '';
  if CmdLang <> '' then
  begin
    for I := 0 to 5 do
      if CmdLang = LangId(I) then Lang := CmdLang;
  end
  else if not WizardSilent then
  begin
    for I := 0 to 5 do
      if LangPage.Values[I] then Lang := LangId(I);
  end;
  if Lang = '' then Exit;
  // Same folder as horeyeus::platform::user_data_dir("perow") on Windows. Only seed files are written here: the
  // browser still moves the data of an earlier name in beside them at its first start.
  Base := GetEnv('LOCALAPPDATA');
  if Base <> '' then
    Dir := AddBackslash(Base) + 'perow'
  else
  begin
    Base := GetEnv('USERPROFILE');
    if Base = '' then Exit;
    Dir := AddBackslash(Base) + '.perow';
  end;
  if not ForceDirectories(Dir) then Exit;
  SaveStringToFile(AddBackslash(Dir) + 'language.seed', Lang + #10, False);
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssPostInstall then
  begin
    WriteLanguageSeed;
    WriteReskinSeed;
  end;
end;
