#define AppName "Redretro"
#define AppVersion "26.12.0"
#define AppPublisher "Wenderson Dias"
#define AppExeName "Redretro.exe"

[Setup]
AppId={{D9BD54BE-72B5-47F3-86F8-25C0858D119A}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher={#AppPublisher}
DefaultDirName={autopf}\Redretro
DefaultGroupName=Redretro
UninstallDisplayIcon={app}\{#AppExeName}
SetupIconFile=..\assets\redretro.ico
OutputDir=..\dist
OutputBaseFilename=Redretro-Setup
ArchitecturesAllowed=x64
ArchitecturesInstallIn64BitMode=x64
PrivilegesRequired=lowest
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
SetupLogging=yes
; Installer contains the Qt runtime and remains independent of the optional driver package.

[Languages]
Name: "portuguese"; MessagesFile: "compiler:Languages\BrazilianPortuguese.isl"
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "Criar atalho na área de trabalho"; GroupDescription: "Atalhos:"; Flags: unchecked
Name: "startup"; Description: "Iniciar com o Windows e manter na bandeja"; GroupDescription: "Inicialização:"; Flags: unchecked

[Files]
Source: "..\dist\Redretro\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\Redretro"; Filename: "{app}\{#AppExeName}"; IconFilename: "{app}\{#AppExeName}"
Name: "{autodesktop}\Redretro"; Filename: "{app}\{#AppExeName}"; IconFilename: "{app}\{#AppExeName}"; Tasks: desktopicon

[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "Redretro"; ValueData: """{app}\{#AppExeName}"" --background"; Flags: uninsdeletevalue; Tasks: startup

[Run]
Filename: "{app}\{#AppExeName}"; Description: "Iniciar Redretro"; Flags: nowait postinstall skipifsilent
