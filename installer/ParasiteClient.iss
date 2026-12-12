; Parasite Client installer (Inno Setup 7). Built by tools\release\make_release.ps1, which passes:
;   /DAppVersion=0.2.0       the version (must match client\src\Version.hpp and the launcher)
;   /DStageDir=<folder>      the files to install (launcher, client DLL, licences), already signed when signing is set up
;   /DSign                   sign the uninstaller and the installer too (with /Sartifact=... for SignTool)
;
; It installs for the current Windows account only (no admin rights, no UAC prompt) into
; %LOCALAPPDATA%\Programs\Parasite Client. Settings, profiles, waypoints and logs live in "data\" next to the launcher
; and are never touched by an install or an update; uninstalling asks before removing them.
;
; Command-line switches for the launcher's one-click updates (launcher\Core\Updater.cs):
;   /VERYSILENT /SUPPRESSMSGBOXES /NORESTART   no windows at all
;   /RELAUNCH                                 start the launcher again when done
;   /DIR="<folder>"                           update the copy in that folder
; And for uninstalling silently: /REMOVEDATA also deletes data\.

#ifndef AppVersion
  #error Pass /DAppVersion=x.y.z (tools\release\make_release.ps1 does)
#endif
#ifndef StageDir
  #error Pass /DStageDir=<folder with the files to install>
#endif

#define AppName "Parasite Client"
#define AppExe "ParasiteLauncher.exe"
#define AppUrl "https://minecraft.parasitegames.studio/"
#define RepoUrl "https://github.com/howlongtillimgone/parasite-client-bedrock"

[Setup]
AppId={{5716AD28-2745-425C-B362-9509F69F45D2}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher=ParasiteGames
AppPublisherURL={#AppUrl}
AppSupportURL={#RepoUrl}/issues
AppUpdatesURL={#RepoUrl}/releases
AppCopyright=Code GPL-3.0; ParasiteGames art all rights reserved
VersionInfoVersion={#AppVersion}.0
VersionInfoCompany=ParasiteGames
VersionInfoDescription={#AppName} setup
VersionInfoProductName={#AppName}
VersionInfoProductVersion={#AppVersion}
; per user, never elevated: updates then install quietly without a UAC prompt
PrivilegesRequired=lowest
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
DisableDirPage=auto
UsePreviousAppDir=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
; Windows 10 1809 or newer (it has .NET Framework 4.7.2, which the launcher needs)
MinVersion=10.0.17763
SetupIconFile=..\launcher\Assets\app.ico
UninstallDisplayIcon={app}\{#AppExe}
UninstallDisplayName={#AppName}
WizardStyle=modern dark
WizardImageFile=art\wizard_100.bmp,art\wizard_125.bmp,art\wizard_150.bmp,art\wizard_200.bmp
WizardSmallImageFile=art\wizard_small_100.bmp,art\wizard_small_125.bmp,art\wizard_small_150.bmp,art\wizard_small_200.bmp
DisableWelcomePage=no
Compression=lzma2/max
SolidCompression=yes
CloseApplications=yes
RestartApplications=no
OutputBaseFilename=ParasiteClient-Setup
#ifdef Sign
SignTool=artifact
SignedUninstaller=yes
#endif

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Messages]
WelcomeLabel2=This installs [name/ver] for your Windows account (no admin rights needed).%n%nParasite Client is a mod client for Minecraft: Bedrock Edition. Its overpowered features only work in your own worlds; on servers and Realms they stay off.%n%nClick Next to continue.
FinishedLabel=[name] is installed. Start the launcher, then click Launch Minecraft & inject.%n%nThe guide is at minecraft.parasitegames.studio.

[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut"; GroupDescription: "Shortcuts:"; Flags: unchecked

[Files]
Source: "{#StageDir}\{#AppExe}"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#StageDir}\ParasiteClient.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#StageDir}\licenses\*"; DestDir: "{app}\licenses"; Flags: ignoreversion recursesubdirs
Source: "{#StageDir}\LICENSE"; DestDir: "{app}"; DestName: "LICENSE.txt"; Flags: ignoreversion
Source: "{#StageDir}\ASSETS-LICENSE.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#StageDir}\THIRD-PARTY.md"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\{#AppExe}"; Comment: "Start Parasite Client"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExe}"; Tasks: desktopicon

[Run]
; after a normal install: a box to tick
Filename: "{app}\{#AppExe}"; Description: "Start Parasite Client"; Flags: nowait postinstall skipifsilent
; after a one-click update (silent, /RELAUNCH): start the new launcher
Filename: "{app}\{#AppExe}"; Parameters: "--updated"; Flags: nowait; Check: WantRelaunch

[UninstallDelete]
; the client copies the launcher made for the game, and the empty folder
Type: filesandordirs; Name: "{app}\data\runtime"

[Code]
const
  LauncherMutex = 'Local\ParasiteClientLauncher';

function HasSwitch(const Name: String): Boolean;
var
  I: Integer;
begin
  Result := False;
  for I := 1 to ParamCount do
    if CompareText(ParamStr(I), Name) = 0 then
      Result := True;
end;

function WantRelaunch: Boolean;
begin
  Result := WizardSilent and HasSwitch('/RELAUNCH');
end;

// The launcher closes itself right after starting an update: give it a few seconds to go.
function InitializeSetup: Boolean;
var
  Waited: Integer;
begin
  Waited := 0;
  while CheckForMutexes(LauncherMutex) and (Waited < 15000) do
  begin
    Sleep(250);
    Waited := Waited + 250;
  end;
  Result := True;
end;

function InitializeUninstall: Boolean;
begin
  Result := True;
  if CheckForMutexes(LauncherMutex) then
  begin
    if UninstallSilent then
      Result := False
    else
      Result := MsgBox('Parasite Client is open. Close the launcher, then click OK to uninstall.', mbInformation, MB_OKCANCEL) = IDOK;
    if Result and CheckForMutexes(LauncherMutex) then
    begin
      MsgBox('The launcher is still open, so nothing was removed. Close it and try again.', mbError, MB_OK);
      Result := False;
    end;
  end;
end;

// Settings, profiles, waypoints, screenshots and logs: kept unless you say otherwise.
procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  RemoveData: Boolean;
begin
  if CurUninstallStep <> usPostUninstall then
    Exit;
  if not DirExists(ExpandConstant('{app}\data')) then
    Exit;
  if UninstallSilent then
    RemoveData := HasSwitch('/REMOVEDATA')
  else
    RemoveData := MsgBox('Also remove your settings, profiles, waypoints, screenshots and logs?' + #13#10#13#10 +
      'Choose No to keep them for next time (they stay in ' + ExpandConstant('{app}\data') + ').',
      mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES;
  if RemoveData then
    DelTree(ExpandConstant('{app}\data'), True, True, True);
  RemoveDir(ExpandConstant('{app}'));
end;
