#ifndef Version
#define Version "1.0.20"
#endif
#ifdef ServerBuild
#define Product "Server"
#define Marker "qtmeet-server.installed"
#define Accent "$00987708"
#define Welcome "Host meetings and manage your network. Includes the optional offline PostgreSQL wizard."
#define Upgrade "Back up the database and data folder before continuing. The server upgrades its database on first start."
#else
#ifdef StreamingBuild
#define Product "StreamingServer"
#define Marker "qtmeet-streamingserver.installed"
#define Accent "$00987708"
#define Welcome "Publish cameras, your screen and computer audio to a paired QtMeet Server."
#define Upgrade "Stop live channels and close QtMeet Streaming Server before continuing."
#else
#define Product "Client"
#define Marker "qtmeet-client.installed"
#define Accent "$00C04055"
#define Welcome "Meet, message and share on your network."
#define Upgrade "Close QtMeet Client before continuing."
#endif
#endif
#define ProductId "QtMeet" + Product
#ifdef StreamingBuild
#define CaptionName "Streaming Server"
#define Art "Server"
#define IconDir "streamer"
#else
#define CaptionName Product
#define Art Product
#define IconDir Product
#endif

[Setup]
AppId={#ProductId}
AppName=QtMeet {#CaptionName}
AppPublisher=QtMeet
AppVersion={#Version}
AppVerName=QtMeet {#CaptionName} {#Version}
DefaultDirName={autopf}\QtMeet {#CaptionName}
DefaultGroupName=QtMeet {#CaptionName}
DisableProgramGroupPage=yes
DisableDirPage=no
UsePreviousAppDir=yes
DisableWelcomePage=no
DisableReadyPage=no
WizardStyle=modern
WizardSizePercent=114,113
WizardResizable=yes
WizardImageFile=art\{#Art}.bmp
WizardSmallImageFile=art\{#Art}-small.bmp
SetupIconFile=..\{#IconDir}\AppIcon.ico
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

[Tasks]
Name: "desktop"; Description: "Create a desktop shortcut"; GroupDescription: "Shortcuts"; Flags: unchecked

[Files]
#ifdef ServerBuild
Source: "..\build\release\postgresql-17.11.exe"; Flags: dontcopy nocompression
#endif
Source: "..\build\release\stage\{#Product}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\QtMeet {#CaptionName}"; Filename: "{app}\{#ProductId}.exe"
Name: "{autodesktop}\QtMeet {#CaptionName}"; Filename: "{app}\{#ProductId}.exe"; Tasks: desktop

[Run]
Filename: "{app}\{#ProductId}.exe"; Description: "Open QtMeet {#CaptionName}"; Flags: nowait postinstall skipifsilent runasoriginaluser

[Code]
var
#ifdef ServerBuild
  DatabasePage: TInputOptionWizardPage;
  DatabaseInfo: TNewStaticText;
  InstalledPG: Boolean;
#endif
  UpgradeDir: String;
  InstalledVersion: String;

#ifdef ServerBuild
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

#endif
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
  if IsInstalled('QtMeet') then begin
    SuppressibleMsgBox('Back up your data and remove the previous combined QtMeet package before installing the standalone apps.',mbInformation,MB_OK,IDOK);
    Result := False;
    exit;
  end;
  Result := not IsInstalled('{#ProductId}');
  if Result then exit;
  Key := 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{#ProductId}_is1';
  if RegQueryStringValue(HKLM64,Key,'InstallLocation',UpgradeDir)
      and (UpgradeDir <> '')
      and RegQueryStringValue(HKLM64,Key,'DisplayVersion',InstalledVersion)
      and StrToVersion(InstalledVersion,Current)
      and StrToVersion('{#Version}',Target)
      and (ComparePackedVersion(Target,Current) > 0) then begin
    UpgradeDir := RemoveBackslashUnlessRoot(UpgradeDir);
    Result := FileExists(UpgradeDir + '\{#Marker}');
  end;
  if not Result then
    SuppressibleMsgBox('An equal or newer version is installed, or the installation could not be verified. Setup will not create a second copy.',mbInformation,MB_OK,IDOK);
end;

procedure InitializeWizard();
begin
  WizardForm.WelcomeLabel1.Font.Color := {#Accent};
  WizardForm.WelcomeLabel1.Font.Size := 18;
  WizardForm.WelcomeLabel1.Caption := 'QtMeet {#CaptionName}';
  WizardForm.WelcomeLabel2.Caption := '{#Welcome}' + #13#10#13#10 +
    'Windows x64    /    Version {#Version}';
  if UpgradeDir <> '' then begin
    WizardForm.DirEdit.Text := UpgradeDir;
    WizardForm.DirEdit.Enabled := False;
    WizardForm.DirBrowseButton.Enabled := False;
    WizardForm.WelcomeLabel1.Caption := 'Upgrade QtMeet {#CaptionName}';
    WizardForm.WelcomeLabel2.Caption := 'Update ' + InstalledVersion + ' to {#Version} in ' + UpgradeDir + '.' + #13#10#13#10 +
      '{#Upgrade}';
  end;
  WizardForm.PageNameLabel.Font.Color := {#Accent};
  WizardForm.NextButton.Caption := 'Continue';
#ifdef ServerBuild
  DatabasePage := CreateInputOptionPage(wpSelectDir, 'Choose your database',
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
#endif
end;

#ifdef ServerBuild

procedure CurPageChanged(CurPageID: Integer);
begin
  if CurPageID = DatabasePage.ID then RefreshDatabaseChoice();
end;

#endif
function SelectionError(): String;
var
  Base: String;
begin
  Result := '';
  Base := AddBackslash(WizardDirValue());
  if (UpgradeDir <> '') and (CompareText(Base,AddBackslash(UpgradeDir)) <> 0) then
    Result := 'An upgrade must use the existing QtMeet folder.'
  else if (UpgradeDir = '') and (IsInstalled('{#ProductId}') or IsInstalled('QtMeet')
      or FileExists(Base+'QtMeetClient.exe') or FileExists(Base+'QtMeetServer.exe') or FileExists(Base+'QtMeetStreamingServer.exe')
      or FileExists(Base+'Client\qtmeet-client.installed') or FileExists(Base+'Server\qtmeet-server.installed')) then
    Result := 'A copy of QtMeet is already installed or the destination is in use. Each app needs its own folder.';
end;

function NextButtonClick(CurPageID: Integer): Boolean;
var
  Problem: String;
begin
  Result := True;
  if CurPageID = wpSelectDir then begin
    Problem := SelectionError();
    if Problem <> '' then begin
      MsgBox(Problem,mbError,MB_OK);
      Result := False;
    end;
  end;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
#ifdef ServerBuild
var
  Code: Integer;
  Reason: String;
#endif
begin
  Result := SelectionError();
  if Result <> '' then exit;
#ifdef ServerBuild
  if DatabasePage.Values[0] and not InstalledPG then begin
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
#endif
end;

#ifndef ServerBuild
const
  RunKey = 'Software\Microsoft\Windows\CurrentVersion\Run';
procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Value: String;
begin
  if CurUninstallStep = usUninstall then
    if RegQueryStringValue(HKCU, RunKey, '{#ProductId}', Value) then
      if CompareText(Value, '"' + ExpandConstant('{app}\{#ProductId}.exe') + '"') = 0 then
        RegDeleteValue(HKCU,RunKey,'{#ProductId}');
end;
#endif
