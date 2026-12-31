#define MyAppName "MHBOX"
#define MyAppVersion "1.0.0"
#define MyAppPublisher "MHBOX"
#define MyAppURL "https://github.com/MH-wlkj/MHBOX"
#define MyAppExeName "MHBOX.exe"

[Setup]
AppId={{9B7780C1-5F2A-4D77-9E2E-7780ABCD1000}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppPublisher={#MyAppPublisher}
AppPublisherURL={#MyAppURL}
AppSupportURL={#MyAppURL}
AppUpdatesURL={#MyAppURL}/releases/latest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=lowest
DefaultDirName={autopf}\{#MyAppName}
DefaultGroupName={#MyAppName}
DisableProgramGroupPage=yes
SetupIconFile=..\..\windows\runner\resources\app_icon.ico
UninstallDisplayIcon={app}\{#MyAppExeName}
OutputDir=..\..\dist
OutputBaseFilename=MHBOX-Setup-{#MyAppVersion}-x64
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
CloseApplications=yes
RestartApplications=no

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"

[Files]
Source: "..\build\Release\MHBOX.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\..\core\windows\sing-box.exe"; DestDir: "{app}\core"; Flags: ignoreversion
Source: "..\..\core\windows\wintun.dll"; DestDir: "{app}\core"; Flags: ignoreversion
Source: "..\..\core\windows\rules\*"; DestDir: "{app}\core\rules"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"
Name: "{group}\Uninstall {#MyAppName}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "{cm:LaunchProgram,{#StringChange(MyAppName, '&', '&&')}}"; Flags: nowait postinstall skipifsilent

[Code]
procedure StopRunningApps();
var
  ResultCode: Integer;
begin
  Exec('taskkill.exe', '/F /IM MHBOX.exe', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
  Exec('taskkill.exe', '/F /IM sing-box.exe', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  StopRunningApps();
  Result := '';
end;

function InitializeUninstall(): Boolean;
begin
  StopRunningApps();
  Result := True;
end;
