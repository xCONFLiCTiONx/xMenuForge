; xMenuForge Inno Setup Script
#define AppName "xMenuForge"
#define AppVersion "1.0.0.0"
#define AppPublisher "xCONFLiCTiONx"
#define AppURL "https://xconflictionx.cc"
#define AppContact "info@xconflictionx.cc"

[Setup]
AppId={{7A4E9C10-5B2D-4F81-A310-9C6E2B410001}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher={#AppPublisher}
AppPublisherURL={#AppURL}
AppSupportURL={#AppURL}
AppUpdatesURL={#AppURL}
AppContact={#AppContact}
DefaultDirName={autopf}\{#AppName}
DisableProgramGroupPage=yes
UninstallDisplayIcon={app}\xMenuForge.ico
OutputDir=dist
OutputBaseFilename=xMenuForge_Setup
SetupIconFile=assets\xMenuForge.ico
Compression=lzma2
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
CloseApplications=no
RestartApplications=no

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Files]
Source: "dist\xMenuForge\xMenuForge.Shell.dll"; DestDir: "{app}"; Flags: ignoreversion restartreplace uninsrestartdelete
Source: "dist\xMenuForge\*"; DestDir: "{app}"; Excludes: "unins*.*,*.pdb,*.old,xMenuForge.Shell.dll"; Flags: ignoreversion recursesubdirs createallsubdirs

[InstallDelete]
Type: files; Name: "{commonprograms}\{#AppName}\xMenuForge Settings.lnk"
Type: dirifempty; Name: "{commonprograms}\{#AppName}"

[Run]
Filename: "{app}\xMenuForge.Host.exe"; Parameters: "--register"; StatusMsg: "Registering Windows 11 Explorer Integration..."; Flags: runhidden waituntilterminated
Filename: "{app}\xMenuForge.Settings.exe"; Description: "Launch xMenuForge Settings"; Flags: nowait postinstall skipifsilent shellexec

[UninstallRun]
Filename: "taskkill.exe"; Parameters: "/F /IM xMenuForge.Settings.exe"; Flags: runhidden; RunOnceId: "KillXMenuForgeSettings"
Filename: "taskkill.exe"; Parameters: "/F /IM xMenuForge.Host.exe"; Flags: runhidden; RunOnceId: "KillXMenuForgeHost"
Filename: "taskkill.exe"; Parameters: "/F /IM DirectoryIconTool.exe"; Flags: runhidden; RunOnceId: "KillXMenuForgeDirIcon"
Filename: "taskkill.exe"; Parameters: "/F /IM UnlockFiles.exe"; Flags: runhidden; RunOnceId: "KillXMenuForgeUnlock"
Filename: "{app}\xMenuForge.Host.exe"; Parameters: "--unregister"; RunOnceId: "UnregisterXMenuForge"; StatusMsg: "Unregistering Explorer Integration..."; Flags: runhidden waituntilterminated
