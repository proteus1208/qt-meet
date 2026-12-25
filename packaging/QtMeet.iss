#ifndef Version
#define Version "1.0.18"
#endif
#define ProductId "QtMeet"
#define Product "Client"
#define Accent "$00C04055"
#define Welcome "Meet, message and host on your network"

[Setup]
AppId={#ProductId}
AppName=QtMeet
AppPublisher=QtMeet
AppVersion={#Version}
AppVerName=QtMeet {#Version}
DefaultDirName={autopf}\QtMeet
DefaultGroupName=QtMeet
DisableProgramGroupPage=yes
DisableDirPage=no
UsePreviousAppDir=yes
UsePreviousSetupType=yes
DisableWelcomePage=no
DisableReadyPage=no
WizardStyle=modern
WizardSizePercent=114,113
WizardResizable=yes
WizardImageFile=art\{#Product}.bmp
WizardSmallImageFile=art\{#Product}-small.bmp
SetupIconFile=..\{#Product}\AppIcon.ico
SetupMutex=Global\QtMeet.Setup
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.17763
OutputBaseFilename={#ProductId}-Setup-{#Version}
Compression=lzma2/fast
SolidCompression=yes
CloseApplications=yes
RestartApplications=no
ChangesAssociations=no
VersionInfoVersion={#Version}.0

[Types]
Name: "client"; Description: "Client only"
Name: "server"; Description: "Server only"
Name: "both"; Description: "Client and server"
Name: "custom"; Description: "Choose components"; Flags: iscustom

[Components]
Name: "client"; Description: "QtMeet Client - chat, calls and meetings"; Types: client both
Name: "server"; Description: "QtMeet Server - hosting and administration"; Types: server both

[Tasks]
Name: "desktop"; Description: "Create desktop shortcuts for the selected apps"; GroupDescription: "Shortcuts"; Flags: unchecked

[Files]
Source: "..\build\release\postgresql-17.11.exe"; Flags: dontcopy nocompression
Source: "..\build\release\stage\Client\*"; DestDir: "{app}\Client"; Components: client; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "..\build\release\stage\Server\*"; DestDir: "{app}\Server"; Components: server; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\QtMeet Client"; Filename: "{app}\Client\QtMeetClient.exe"; Components: client
Name: "{group}\QtMeet Server"; Filename: "{app}\Server\QtMeetServer.exe"; Components: server
Name: "{autodesktop}\QtMeet Client"; Filename: "{app}\Client\QtMeetClient.exe"; Components: client; Tasks: desktop
Name: "{autodesktop}\QtMeet Server"; Filename: "{app}\Server\QtMeetServer.exe"; Components: server; Tasks: desktop

[Run]
Filename: "{app}\Server\QtMeetServer.exe"; Description: "Open QtMeet Server"; Components: server; Flags: nowait postinstall skipifsilent runasoriginaluser
Filename: "{app}\Client\QtMeetClient.exe"; Description: "Open QtMeet Client"; Components: client; Flags: nowait postinstall skipifsilent runasoriginaluser

[Code]
var
  DatabasePage: TInputOptionWizardPage;
  DatabaseInfo: TNewStaticText;
  InstalledPG: Boolean;
  UpgradeDir: String;
  InstalledVersion: String;

function PostgreSQLStatus(): String;
var
  Code: Integer;
  Cmd: String;
begin
  Result := '';
  if RegKeyExists(HKLM64, 'SOFTWARE\PostgreSQL\Installations')
       or RegKeyExists(HKLM32, 'SOFTWARE\PostgreSQL\Installations') then begin
    Result := 'An existing PostgreSQL installation was found. Use it or select SQLite in Settings.';
    exit;
  end;
  Cmd := '-NoProfile -NonInteractive -Command "try { ' +
    'if ([Net.NetworkInformation.IPGlobalProperties]::GetIPGlobalProperties().GetActiveTcpListeners().Port -contains 5432) { exit 11 }; ' +
    'if (Get-Service -Name ''postgres*'' -ErrorAction SilentlyContinue) { exit 12 }; exit 0 } catch { exit 13 }"';
  if not Exec(ExpandConstant('{sys}\WindowsPowerShell\v1.0\powershell.exe'),Cmd,'',SW_HIDE,ewWaitUntilTerminated,Code)
    then Code := 13;
  case Code of
    0: Result := '';
    11: Result := 'Port 5432 is already in use. Setup will leave the running service unchanged.';
    12: Result := 'A PostgreSQL service already exists. You can connect to it from the server settings.';
  else
    Result := 'Setup could not verify the database environment. PostgreSQL installation is disabled.';
  end;
end;

procedure RefreshDatabaseChoice();
var
  Reason: String;
begin
  Reason := PostgreSQLStatus();
  DatabasePage.CheckListBox.ItemEnabled[0] := Reason = '';
  if Reason <> '' then DatabasePage.Values[0] := False;
  if Reason = '' then
    Reason := 'Port 5432 is available. Choose the optional installation to open the PostgreSQL wizard. You will choose its password and location there.';
  DatabaseInfo.Caption := Reason + #13#10#13#10 +
    'SQLite works immediately. To use PostgreSQL, create a database and role, then open Settings > Database settings in QtMeet Server and select Test, Set up or migrate, then Save.';
end;

function IsInstalled(ProductId: String): Boolean;
var
  Key: String;
begin
  Key := 'Software\Microsoft\Windows\CurrentVersion\Uninstall\' + ProductId + '_is1';
  Result := RegKeyExists(HKLM64,Key) or RegKeyExists(HKLM32,Key)
         or RegKeyExists(HKCU64,Key) or RegKeyExists(HKCU32,Key);
end;

function InitializeSetup(): Boolean;
var
  Key: String;
  Current, Target: Int64;
begin
  UpgradeDir := '';
  Result := not IsInstalled('QtMeet');
  if Result then exit;
  Key := 'Software\Microsoft\Windows\CurrentVersion\Uninstall\QtMeet_is1';
  if RegQueryStringValue(HKLM64,Key,'InstallLocation',UpgradeDir)
      and (UpgradeDir <> '')
      and RegQueryStringValue(HKLM64,Key,'DisplayVersion',InstalledVersion)
      and StrToVersion(InstalledVersion,Current)
      and StrToVersion('{#Version}',Target)
      and (ComparePackedVersion(Target,Current) > 0) then begin
    UpgradeDir := RemoveBackslashUnlessRoot(UpgradeDir);
    Result := FileExists(UpgradeDir + '\Client\qtmeet-client.installed')
           or FileExists(UpgradeDir + '\Server\qtmeet-server.installed');
  end;
  if not Result then
    SuppressibleMsgBox('An equal or newer version is installed, or the installation could not be verified. Setup will not create a second copy.',mbInformation,MB_OK,IDOK);
end;

procedure InitializeWizard();
begin
  WizardForm.WelcomeLabel1.Font.Color := {#Accent};
  WizardForm.WelcomeLabel1.Font.Size := 18;
  WizardForm.WelcomeLabel1.Caption := 'QtMeet';
  WizardForm.WelcomeLabel2.Caption := '{#Welcome}' + #13#10#13#10 +
    'Choose Client, Server or both. All application files and the optional PostgreSQL installer are included.' + #13#10#13#10 +
    'Windows x64    /    Version {#Version}';
  if UpgradeDir <> '' then begin
    WizardForm.DirEdit.Text := UpgradeDir;
    WizardForm.DirEdit.Enabled := False;
    WizardForm.DirBrowseButton.Enabled := False;
    WizardForm.WelcomeLabel1.Caption := 'Upgrade QtMeet';
    WizardForm.WelcomeLabel2.Caption := 'Update ' + InstalledVersion + ' to {#Version} in ' + UpgradeDir + '.' + #13#10#13#10 +
      'Close both apps. Back up the database and server data folder before continuing. The server upgrades its database on first start.';
  end;
  WizardForm.PageNameLabel.Font.Color := {#Accent};
  WizardForm.NextButton.Caption := 'Continue';
  DatabasePage := CreateInputOptionPage(wpSelectComponents, 'Choose your database',
      'QtMeet includes SQLite. PostgreSQL is optional.','',False,False);
  DatabasePage.Add('Install PostgreSQL 17.11 using the included offline wizard');
  DatabasePage.Values[0] := False;
  DatabasePage.CheckListBox.Height := ScaleY(48);
  DatabaseInfo := TNewStaticText.Create(DatabasePage);
  DatabaseInfo.Parent := DatabasePage.Surface;
  DatabaseInfo.AutoSize := False;
  DatabaseInfo.Left := 0;
  DatabaseInfo.Top := ScaleY(56);
  DatabaseInfo.Width := DatabasePage.SurfaceWidth;
  DatabaseInfo.Height := DatabasePage.SurfaceHeight - ScaleY(56);
  DatabaseInfo.WordWrap := True;
end;

function ShouldSkipPage(PageID: Integer): Boolean;
begin
  Result := (PageID = DatabasePage.ID) and not WizardIsComponentSelected('server');
end;

procedure CurPageChanged(CurPageID: Integer);
begin
  if CurPageID = DatabasePage.ID then RefreshDatabaseChoice();
end;

function SelectionError(): String;
var
  Base: String;
begin
  Result := '';
  Base := AddBackslash(WizardDirValue());
  if (UpgradeDir <> '') and (CompareText(Base,AddBackslash(UpgradeDir)) <> 0) then
    Result := 'An upgrade must use the existing QtMeet folder.'
  else if (UpgradeDir = '') and IsInstalled('QtMeet') then
    Result := 'QtMeet has already been installed.'
  else if not WizardIsComponentSelected('client') and not WizardIsComponentSelected('server') then
    Result := 'Choose Client, Server or both.'
  else if (UpgradeDir <> '') and
     ((FileExists(Base+'Client\qtmeet-client.installed') and not WizardIsComponentSelected('client')) or
      (FileExists(Base+'Server\qtmeet-server.installed') and not WizardIsComponentSelected('server'))) then
    Result := 'Keep all installed components selected to update them together.'
  else if WizardIsComponentSelected('client') and
    (IsInstalled('QtMeetClient') or (FileExists(Base+'Client\QtMeetClient.exe') and
      ((UpgradeDir='') or not FileExists(Base+'Client\qtmeet-client.installed')))) then
    Result := 'A separate QtMeet Client is installed. Remove it before continuing.'
  else if WizardIsComponentSelected('server') and
    (IsInstalled('QtMeetServer') or (FileExists(Base+'Server\QtMeetServer.exe') and
      ((UpgradeDir='') or not FileExists(Base+'Server\qtmeet-server.installed')))) then
    Result := 'A separate QtMeet Server is installed. Remove it before continuing.';
end;

function NextButtonClick(CurPageID: Integer): Boolean;
begin
  Result := True;
  if (CurPageID = wpSelectComponents) and (SelectionError() <> '') then begin
    MsgBox(SelectionError(),mbError,MB_OK);
    Result := False;
  end;
  if CurPageID = wpSelectDir then begin
    if FileExists(AddBackslash(WizardDirValue()) + 'QtMeetClient.exe')
      or FileExists(AddBackslash(WizardDirValue()) + 'QtMeetServer.exe') then begin
      MsgBox('This folder already contains QtMeet. Choose a separate folder.',mbError,MB_OK);
      Result := False;
    end;
  end;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  Code: Integer;
  Reason: String;
begin
  Result := '';
  Result := SelectionError();
  if Result <> '' then exit;
  if WizardIsComponentSelected('server') and DatabasePage.Values[0] and not InstalledPG then begin
    Reason := PostgreSQLStatus();
    if Reason <> '' then begin
      RefreshDatabaseChoice();
      Result := Reason + ' Continue with PostgreSQL unchecked.';
      exit;
    end;
    ExtractTemporaryFile('postgresql-17.11.exe');
    if not Exec(ExpandConstant('{tmp}\postgresql-17.11.exe'),'', '', SW_SHOW, ewWaitUntilTerminated, Code)
       or (Code <> 0) then begin
      DatabasePage.Values[0] := False;
      RefreshDatabaseChoice();
      Result := 'The PostgreSQL wizard did not finish. Retry or continue with SQLite.';
    end else
      InstalledPG := True;
  end;
end;

const
  RunKey = 'Software\Microsoft\Windows\CurrentVersion\Run';
procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Value: String;
begin
  if CurUninstallStep = usUninstall then
    if RegQueryStringValue(HKCU, RunKey, 'QtMeetClient', Value) then
      if CompareText(Value, '"' + ExpandConstant('{app}\Client\QtMeetClient.exe') + '"') = 0 then
        RegDeleteValue(HKCU,RunKey,'QtMeetClient');
end;
