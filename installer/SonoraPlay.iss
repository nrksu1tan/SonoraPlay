; Sonora Play installer script for Inno Setup 6.3 or newer (Inno Setup 7 works as well).
;
; CI (.github/workflows/build.yaml) compiles it like this:
;   ISCC.exe /DAppVersion=1.2.3 /DVersionLabel=1.2.3 /DBuildDir=<cmake build dir> /O<output dir> installer\SonoraPlay.iss
; Locally, after building the x64-Release preset (see README.md):
;   ISCC.exe /DAppVersion=1.2.3 installer\SonoraPlay.iss
; which writes installer\Output\SonoraPlay-1.2.3-setup.exe.
;
; Names shared with the application. Keep them identical to the app's code when renaming anything:
;   AppMutexName        named mutex the app creates at startup (used to detect a running instance)
;   AutostartValueName  value under HKCU\Software\Microsoft\Windows\CurrentVersion\Run that the app's
;                       "start with Windows" option writes (AppSettings::GetAutostartName in app/AppSettings.cpp)
;   AppUserModelID      AppUserModelID the app passes to WinToast
;   ToastShortcutName   per-user Start menu shortcut that WinToast creates at runtime (removed on uninstall)
;
; User settings (the config file in the user profile and HKCU\Software\<app>) are never touched here, so
; they survive upgrades and uninstalling.

#if Ver < EncodeVer(6, 3, 0)
  #error Inno Setup 6.3 or newer is required
#endif

#define AppName            "Sonora Play"
; base name of the exe and of the setup/zip files; CI passes its APP_NAME
#ifndef AppExeBase
  #define AppExeBase       "SonoraPlay"
#endif
#define AppExeName         AppExeBase + ".exe"
#define AppPublisher       "Nursultan"
#define AppURL             "https://github.com/nrksu1tan/SonoraPlay"

#define AppMutexName       "SonoraPlay_AppMutex"
#define AutostartValueName "SonoraPlay"
#define AppUserModelID     "SonoraPlay.SonoraPlay"
#define ToastShortcutName  "Sonora Play"
#define FirewallRuleName   "Sonora Play"

; numeric version (x.y.z or x.y.z.w), used for the version resource of the setup exe
#ifndef AppVersion
  #define AppVersion       "0.0.0"
#endif
; version shown to users and used in the file name: 1.2.3, 1.2.3-beta.1 or 1.2.3-ci.45
#ifndef VersionLabel
  #define VersionLabel     AppVersion
#endif
; directory that contains the built exe (relative to this file or absolute)
#ifndef BuildDir
  #define BuildDir         "..\out\build\x64-Release"
#endif
#ifndef IconFile
  #define IconFile         "..\res\SonoraPlay.ico"
#endif

[Setup]
; Never change the AppId: Windows identifies this installation by it (upgrades, Apps & features entry)
AppId={{19D286A2-4128-4B03-9748-726D295D8D17}
AppName={#AppName}
AppVersion={#VersionLabel}
AppVerName={#AppName} {#VersionLabel}
AppPublisher={#AppPublisher}
AppPublisherURL={#AppURL}
AppSupportURL={#AppURL}/issues
AppUpdatesURL={#AppURL}/releases
AppCopyright=Copyright (C) 2026 Nursultan. Based on ShairportQt by Frank Friemel.
AppComments=AirPlay audio receiver for Windows, formerly ShairportQt by Frank Friemel
VersionInfoVersion={#AppVersion}
VersionInfoProductName={#AppName}
; (the code signing checks the product name and version, see docs/CODE_SIGNING.md)
VersionInfoProductVersion={#AppVersion}
VersionInfoDescription={#AppName} Setup
DefaultDirName={autopf}\{#AppName}
DisableProgramGroupPage=yes
DisableWelcomePage=no
LicenseFile=..\LICENSE
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
; Windows 10 1809, the oldest version Qt 6 supports
MinVersion=10.0.17763
; detects a running app (setup and uninstall); the [Code] below offers to close it first
AppMutex={#AppMutexName},Global\{#AppMutexName}
SetupMutex=SonoraPlaySetup,Global\SonoraPlaySetup
; fallback for app versions without the mutex: Restart Manager closes the exe if it's in use
CloseApplications=yes
RestartApplications=no
UninstallDisplayName={#AppName}
UninstallDisplayIcon={app}\{#AppExeName}
SetupIconFile={#IconFile}
OutputDir=Output
OutputBaseFilename={#AppExeBase}-{#VersionLabel}-setup
Compression=lzma2/max
SolidCompression=yes
#if Ver >= EncodeVer(6, 6, 0)
WizardStyle=modern dynamic
#else
WizardStyle=modern
#endif
ShowLanguageDialog=auto
; the optional autostart value goes to HKCU of the user running Setup, exactly like the app's own option
UsedUserAreasWarning=no

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "russian"; MessagesFile: "compiler:Languages\Russian.isl"

[Messages]
english.WelcomeLabel2=This will install [name/ver] on your computer.%n%nSonora Play is an AirPlay audio receiver for Windows. It continues ShairportQt by Frank Friemel, which is based on Shairport by James Laird. Sonora Play is free software under the GNU General Public License v3.%n%nIt is recommended that you close all other applications before continuing.
russian.WelcomeLabel2=Программа установит [name/ver] на ваш компьютер.%n%nSonora Play — приёмник звука AirPlay для Windows. Это продолжение ShairportQt Франка Фримеля (Frank Friemel), основанного на Shairport Джеймса Лэрда (James Laird). Sonora Play — свободная программа под лицензией GNU General Public License v3.%n%nРекомендуется закрыть все прочие приложения перед тем, как продолжить.

[CustomMessages]
english.GroupStartup=Startup:
english.TaskAutostart=Start {#AppName} when I sign in to Windows
english.StatusFirewall=Adding Windows Firewall rules...
english.CloseAppQuestion={#AppName} is running and has to be closed to continue.%n%nClose it now?
russian.GroupStartup=Автозапуск:
russian.TaskAutostart=Запускать {#AppName} при входе в Windows
russian.StatusFirewall=Добавление правил брандмауэра Windows...
russian.CloseAppQuestion=Программа {#AppName} запущена, и её нужно закрыть, чтобы продолжить.%n%nЗакрыть её сейчас?

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked
Name: "autostart"; Description: "{cm:TaskAutostart}"; GroupDescription: "{cm:GroupStartup}"; Flags: unchecked

[Files]
Source: "{#BuildDir}\{#AppExeName}"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\LICENSE"; DestDir: "{app}"; DestName: "LICENSE.txt"; Flags: ignoreversion
Source: "..\README.md"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\{#AppExeName}"; WorkingDir: "{app}"; Comment: "AirPlay audio receiver"; AppUserModelID: "{#AppUserModelID}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExeName}"; WorkingDir: "{app}"; Comment: "AirPlay audio receiver"; AppUserModelID: "{#AppUserModelID}"; Tasks: desktopicon

[Registry]
; the same value the app's "start with Windows" option writes, so the app shows the option as enabled
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "{#AutostartValueName}"; ValueData: """{app}\{#AppExeName}"" --background"; Tasks: autostart; Flags: uninsdeletevalue

[Run]
; Inbound rules for the exe (RTSP and HTTP over TCP; audio, control and timing over UDP) on private and
; domain networks. Rules with the same name are deleted first, so reinstalls and upgrades don't pile them up.
Filename: "{sys}\netsh.exe"; Parameters: "advfirewall firewall delete rule name=""{#FirewallRuleName}"""; Flags: runhidden; StatusMsg: "{cm:StatusFirewall}"
Filename: "{sys}\netsh.exe"; Parameters: "advfirewall firewall add rule name=""{#FirewallRuleName}"" dir=in action=allow program=""{app}\{#AppExeName}"" protocol=TCP profile=private,domain enable=yes"; Flags: runhidden; StatusMsg: "{cm:StatusFirewall}"
Filename: "{sys}\netsh.exe"; Parameters: "advfirewall firewall add rule name=""{#FirewallRuleName}"" dir=in action=allow program=""{app}\{#AppExeName}"" protocol=UDP profile=private,domain enable=yes"; Flags: runhidden; StatusMsg: "{cm:StatusFirewall}"
Filename: "{app}\{#AppExeName}"; Description: "{cm:LaunchProgram,{#AppName}}"; Flags: nowait postinstall skipifsilent runasoriginaluser
; silent update started by the app with /relaunch=1 (see docs/RELEASING.md): start the new version afterwards
Filename: "{app}\{#AppExeName}"; Parameters: "{param:relaunchargs|}"; Flags: nowait runasoriginaluser; Check: ShouldRelaunch

[UninstallRun]
Filename: "{sys}\netsh.exe"; Parameters: "advfirewall firewall delete rule name=""{#FirewallRuleName}"""; Flags: runhidden; RunOnceId: "DeleteFirewallRules"

[UninstallDelete]
; Start menu shortcut that WinToast creates for the current user. Settings are deliberately kept.
Type: files; Name: "{userprograms}\{#ToastShortcutName}.lnk"

[Code]
const
  AppMutexes = '{#AppMutexName},Global\{#AppMutexName}';
  RunKey = 'Software\Microsoft\Windows\CurrentVersion\Run';

function IsAppRunning(): Boolean;
begin
  Result := CheckForMutexes(AppMutexes);
end;

{ Polls until the app has exited or TimeoutMs have passed. Returns True if it isn't running. }
function WaitForAppExit(TimeoutMs: Integer): Boolean;
var
  Waited: Integer;
begin
  Waited := 0;
  while IsAppRunning() and (Waited < TimeoutMs) do
  begin
    Sleep(250);
    Waited := Waited + 250;
  end;
  Result := not IsAppRunning();
end;

{ Ends all running instances. The app has no "quit" command, so the process is terminated; it saves its
  settings as soon as they change, so nothing is lost. }
procedure TerminateApp();
var
  ResultCode: Integer;
begin
  Exec(ExpandConstant('{sys}\taskkill.exe'), '/F /IM "{#AppExeName}"', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
  WaitForAppExit(5000);
end;

{ Runs right before Inno's own AppMutex check, which still asks the user to close the app if it keeps running.
  When the app starts a silent update itself, it quits right away: give it a few seconds to do so. }
procedure CloseRunningApp(Silent: Boolean);
begin
  if not IsAppRunning() then
    Exit;
  if Silent then
  begin
    if not WaitForAppExit(10000) then
      TerminateApp();
  end
  else if not WaitForAppExit(2000) then
  begin
    if SuppressibleMsgBox(CustomMessage('CloseAppQuestion'), mbConfirmation, MB_YESNO, IDYES) = IDYES then
      TerminateApp();
  end;
end;

{ /readyfile=<file>: an update started by the app (see docs/RELEASING.md). Setup runs with administrator rights
  now: the file tells the app to quit, then Setup installs and starts it again. }
function InitializeSetup(): Boolean;
var
  ReadyFile: String;
begin
  ReadyFile := ExpandConstant('{param:readyfile|}');
  if ReadyFile <> '' then
    SaveStringToFile(ReadyFile, 'ready', False);
  CloseRunningApp(WizardSilent());
  Result := True;
end;

function ShouldRelaunch(): Boolean;
begin
  Result := WizardSilent() and (ExpandConstant('{param:relaunch|0}') = '1');
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Value: String;
  ResultCode: Integer;
begin
  case CurUninstallStep of
    usAppMutexCheck:
      CloseRunningApp(UninstallSilent());
    usUninstall:
      { last resort for app versions without the mutex: a running exe can't be deleted }
      Exec(ExpandConstant('{sys}\taskkill.exe'), '/F /IM "{#AppExeName}"', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
    usPostUninstall:
      { the app's own "start with Windows" option may have written the value: remove it if it points here }
      if RegQueryStringValue(HKCU, RunKey, '{#AutostartValueName}', Value) and
         (Pos(Lowercase(ExpandConstant('{app}')), Lowercase(Value)) > 0) then
        RegDeleteValue(HKCU, RunKey, '{#AutostartValueName}');
  end;
end;
