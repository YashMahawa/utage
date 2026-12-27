; Installer for one user, no administrator needed. iscc /DVersion=0.1.0 /DArch=x64 /DSource=... utage.iss
[Setup]
AppId={{6B0B1F1E-6B7D-4B53-9E9B-0B6E1A5D77C2}
AppName=Utage
AppVersion={#Version}
AppPublisher=Utage
AppPublisherURL=https://utage.vexlor.dev
DefaultDirName={autopf}\Utage
PrivilegesRequired=lowest
DisableDirPage=yes
DisableProgramGroupPage=yes
DisableReadyPage=yes
#if Arch == "arm64"
ArchitecturesAllowed=arm64
ArchitecturesInstallIn64BitMode=arm64
#else
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
#endif
MinVersion=10.0.18362
OutputBaseFilename=Utage-windows-{#Arch}-setup
SetupIconFile=..\icon\utage.ico
UninstallDisplayIcon={app}\Utage.exe
WizardStyle=modern
Compression=lzma2/max
SolidCompression=yes
CloseApplications=no
[Files]
Source: "{#Source}\*"; DestDir: "{app}"; Flags: recursesubdirs ignoreversion
[Icons]
Name: "{autoprograms}\Utage"; Filename: "{app}\Utage.exe"; AppUserModelID: "dev.agichaos.utage"
[Run]
Filename: "{app}\Utage.exe"; Flags: nowait postinstall; Description: "Open Utage"; Check: not Updating
Filename: "{app}\Utage.exe"; Parameters: "--{param:UPDATE|background}"; Flags: nowait; Check: Updating
[UninstallRun]
Filename: "{app}\Utage.exe"; Parameters: "--quit"; RunOnceId: "quit"; Flags: runhidden
[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueName: "Utage"; ValueType: none; Flags: uninsdeletevalue dontcreatekey
[Code]
function Updating: Boolean;
begin
  Result := ExpandConstant('{param:UPDATE|}') <> '';
end;
function PrepareToInstall(var NeedsRestart: Boolean): String;
var r: Integer;
begin
  if FileExists(ExpandConstant('{app}\Utage.exe')) then begin
    Exec(ExpandConstant('{app}\Utage.exe'), '--quit', '', SW_HIDE, ewWaitUntilTerminated, r);
    Sleep(1500);
  end;
  Result := '';
end;
