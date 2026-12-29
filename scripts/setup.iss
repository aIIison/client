; The Windows setup, p2sr-client-<version>-setup.exe (#1986). scripts/package.ps1 compiles it with Inno Setup
; (scripts/lib/inno.ps1) from the same files as the zip.
; It installs what scripts/install.ps1 installs, into the same folder and with the same shortcuts, so either can replace
; the other's install, and the client's own updates work after both. It needs no admin rights, and never touches the
; user data folder, Portal 2 or Steam.

; AppName is also the name of the folder and the shortcuts. scripts/test_setup.ps1 gives another one, to leave a real
; install alone.
#ifndef AppName
  #define AppName "P2SR Client"
#endif

; scripts/make_icons.py makes the pictures.
#define Res SourcePath + "\..\res"

[Setup]
AppId={#AppName}
AppName={#AppName}
AppVersion={#Version}
AppPublisher=P2SR Client
AppPublisherURL=https://github.com/aIIison/client
VersionInfoProductTextVersion={#Version}
OutputDir={#Output}
OutputBaseFilename={#OutputName}
Compression=lzma2/max
SolidCompression=yes

PrivilegesRequired=lowest
DefaultDirName={localappdata}\Programs\{#AppName}
UninstallDisplayName={#AppName}
UninstallDisplayIcon={app}\p2sr.exe

; one page before the install, the desktop shortcut's.
DisableDirPage=yes
DisableProgramGroupPage=yes
DisableReadyPage=yes
DefaultGroupName={#AppName}
WizardStyle=modern dynamic
WizardImageFile={#Res}\setup_side.png
WizardImageFileDynamicDark={#Res}\setup_side.png
WizardSmallImageFile={#Res}\p2sr.png
WizardSmallImageFileDynamicDark={#Res}\p2sr.png
SetupIconFile={#Res}\p2sr.ico

; Setup would offer to close Portal 2. It asks the player to do that instead (PrepareToInstall below).
CloseApplications=no

[Tasks]
Name: desktop; Description: "Add {#AppName} to the desktop"

; an older install's files go first, so nothing of it stays behind. update\ holds an update the client was about to
; install: it would replace what is installed here.
[InstallDelete]
Type: filesandordirs; Name: "{app}\ui"
Type: filesandordirs; Name: "{app}\triggers"
Type: filesandordirs; Name: "{app}\mods"
Type: filesandordirs; Name: "{app}\viewsnaps"
Type: filesandordirs; Name: "{app}\dxvk"
Type: filesandordirs; Name: "{app}\saves"
Type: filesandordirs; Name: "{app}\splash"
Type: filesandordirs; Name: "{app}\update"
Type: files; Name: "{app}\Uninstall.cmd"

; the zip's own installer isn't needed here.
[Files]
Source: "{#Stage}\*"; DestDir: "{app}"; Excludes: "Install.cmd,install.ps1"; Flags: ignoreversion recursesubdirs createallsubdirs

; the running game has the same app ID (src/os/taskbar_windows.cpp), so that on the taskbar it and a pinned shortcut are one
; button. The safe mode has none: a pin of the game could be taken for it.
[Icons]
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\p2sr.exe"; Comment: "Start Portal 2 with P2SR Client"; AppUserModelID: "P2SR.Client"; Tasks: desktop
Name: "{group}\{#AppName}"; Filename: "{app}\p2sr.exe"; Comment: "Start Portal 2 with P2SR Client"; AppUserModelID: "P2SR.Client"
Name: "{group}\{#AppName} (safe mode)"; Filename: "{app}\p2sr.exe"; Parameters: "-p2sr_safe"; Comment: "Start Portal 2 with P2SR Client and every mod off"
Name: "{group}\Uninstall {#AppName}"; Filename: "{uninstallexe}"; Comment: "Remove P2SR Client and its shortcuts"

[Run]
Filename: "{app}\p2sr.exe"; Description: "Start {#AppName} now (Steam has to be running)"; Flags: postinstall nowait skipifsilent unchecked

; the client's updates add files that this setup didn't. A new folder in the package belongs here and above. The two
; folders at the end stay otherwise when an install from the zip made them.
[UninstallDelete]
Type: files; Name: "{app}\*"
Type: filesandordirs; Name: "{app}\ui"
Type: filesandordirs; Name: "{app}\triggers"
Type: filesandordirs; Name: "{app}\mods"
Type: filesandordirs; Name: "{app}\viewsnaps"
Type: filesandordirs; Name: "{app}\dxvk"
Type: filesandordirs; Name: "{app}\saves"
Type: filesandordirs; Name: "{app}\splash"
Type: filesandordirs; Name: "{app}\update"
Type: dirifempty; Name: "{app}"
Type: dirifempty; Name: "{group}"

[Messages]
WizardSelectTasks=Install {#AppName}
SelectTasksDesc=A Portal 2 speedrunning client
SelectTasksLabel2=It gets a folder of its own. Portal 2 and Steam aren't changed: started from Steam, the game runs without the client, as before.
FinishedHeadingLabel={#AppName} is installed
FinishedLabel=Start Steam, then {#AppName} from the desktop or the Start menu. It keeps itself up to date.
ClickFinish=

[Code]
const
  GameRunsText = 'Portal 2 is running with P2SR Client. Close the game, then try again.';

// whether the client in the install folder is running: Windows lets nobody write to a program that is.
function ClientRuns: Boolean;
var
  Client: String;
  Stream: TFileStream;
begin
  Result := False;
  Client := ExpandConstant('{app}\p2sr.exe');

  if FileExists(Client) then
  try
    Stream := TFileStream.Create(Client, fmOpenReadWrite or fmShareDenyNone);
    Stream.Free;
  except
    Result := True;
  end;
end;

// whether the install folder is in the game's folder, where nothing may be written (only /DIR= can ask for that).
function InsideGame: Boolean;
var
  Folder: String;
begin
  Result := False;
  Folder := ExpandConstant('{app}');

  while (not Result) and (ExtractFileDir(Folder) <> Folder) do
  begin
    Result := FileExists(Folder + '\portal2.exe');
    Folder := ExtractFileDir(Folder);
  end;
end;

// a text here stops the install and is shown to the player.
function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := '';

  if InsideGame then
    Result := 'This folder is inside the Portal 2 install. Install P2SR Client outside the game.'
  else if ClientRuns then
    Result := GameRunsText;
end;

// the first page is the last one before the install.
procedure CurPageChanged(CurPageID: Integer);
begin
  if CurPageID = wpSelectTasks then
    WizardForm.NextButton.Caption := SetupMessage(msgButtonInstall);
end;

// the client updates itself, so the version in Windows' list of apps would soon be wrong: it shows none.
procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssPostInstall then
    RegDeleteValue(HKCU, 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{#AppName}_is1', 'DisplayVersion');
end;

function InitializeUninstall: Boolean;
begin
  Result := not ClientRuns;

  if not Result then
    SuppressibleMsgBox(GameRunsText, mbError, MB_OK, IDOK);
end;
