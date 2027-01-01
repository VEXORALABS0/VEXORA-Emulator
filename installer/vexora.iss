; VEXORA Emulator custom installer (Inno Setup)
; Build with: iscc.exe installer\vexora.iss

#define AppName "VEXORA Emulator"
#define AppVersion "1.0.0"
#define AppPublisher "VEXORA"
#define AppExeName "Vexora.exe"

[Setup]
AppId={{B7F3A1E2-9C4D-4E8A-B2F1-7D6C5E3A9B0C}}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher={#AppPublisher}
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
OutputDir=dist
OutputBaseFilename=VEXORA-Setup-{#AppVersion}
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
PrivilegesRequired=lowest
ArchitecturesAllowed=x64
ArchitecturesInstallIn64BitMode=x64
UninstallDisplayIcon={app}\{#AppExeName}
SetupIconFile=assets\vexora.ico
WizardImageFile=assets\vexora_logo.png
WizardSmallImageFile=assets\vexora_logo_red.png

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut"; GroupDescription: "Additional shortcuts:"; Flags: unchecked
Name: "quicklaunch"; Description: "Pin to taskbar (Windows 10+)"; GroupDescription: "Additional shortcuts:"; Flags: unchecked

[Files]
Source: "build\Release\Vexora.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "setup_engine.ps1"; DestDir: "{app}"; Flags: ignoreversion
Source: "README.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "profiles\*"; DestDir: "{app}\profiles"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "assets\*"; DestDir: "{app}\assets"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "tools\*.ps1"; DestDir: "{app}\tools"; Flags: ignoreversion
Source: "dist\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs skipifsourcedoesntexist

[Icons]
Name: "{group}\{#AppName}"; Filename: "{app}\{#AppExeName}"
Name: "{group}\Uninstall {#AppName}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExeName}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#AppExeName}"; Description: "Launch {#AppName}"; Flags: nowait postinstall skipifsilent

[Code]
procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssPostInstall then
  begin
    // Create runtime folders expected by the engine.
    ForceDirectories(ExpandConstant('{app}\logs'));
    ForceDirectories(ExpandConstant('{app}\screenshots'));
    ForceDirectories(ExpandConstant('{app}\share'));
    ForceDirectories(ExpandConstant('{app}\macros'));
  end;
end;
