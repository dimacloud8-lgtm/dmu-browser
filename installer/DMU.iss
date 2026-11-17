; Збірка:  iscc /DAppVersion=0.9.0 /DSourceDir=..\dist\DMU installer\DMU.iss
; (Build-Windows.ps1 -CreateInstaller передає параметри автоматично.)
#ifndef AppVersion
  #define AppVersion "0.9.0"
#endif
#ifndef SourceDir
  #define SourceDir "..\dist\DMU"
#endif
#define AppName "DMU Browser"
#define AppPublisher "DMM_Studio Pro"
#define AppExeName "DMU.exe"
#define RegKey "Software\Clients\StartMenuInternet\DMU Browser"

[Setup]
AppId={{9B77F0B1-5D7A-4F14-8B34-9A2B6D0C4E21}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher={#AppPublisher}
AppCopyright=(c) 2026 Мартинів Д., DMM_Studio Pro, Україна, Львів
VersionInfoVersion={#AppVersion}
VersionInfoCompany={#AppPublisher}
VersionInfoDescription={#AppName} Setup
DefaultDirName={autopf}\DMU Browser
DefaultGroupName=DMU Browser
OutputDir=..\dist
OutputBaseFilename=DMU-Browser-Setup-{#AppVersion}-x64
SetupIconFile=..\resources\icons\dmu.ico
UninstallDisplayIcon={app}\{#AppExeName}
LicenseFile=..\LICENSE.txt
ArchitecturesInstallIn64BitMode=x64
ArchitecturesAllowed=x64
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
CloseApplications=yes
; Підпишіть інсталятор у релізному конвеєрі захищеним ключем підпису коду.

[Languages]
Name: "ukrainian"; MessagesFile: "compiler:Languages\Ukrainian.isl"
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\DMU Browser"; Filename: "{app}\{#AppExeName}"
Name: "{group}\DMU Browser (приватне вікно)"; Filename: "{app}\{#AppExeName}"; Parameters: "--private"
Name: "{group}\DMU Browser (Tor)"; Filename: "{app}\{#AppExeName}"; Parameters: "--tor"
Name: "{autodesktop}\DMU Browser"; Filename: "{app}\{#AppExeName}"; Tasks: desktopicon

[Registry]
; Реєстрація в «Програми за замовчуванням» (користувач сам обирає браузер у Параметрах Windows).
Root: HKA; Subkey: "Software\Classes\DMUHTML"; ValueType: string; ValueName: ""; ValueData: "DMU Browser URL"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\DMUHTML"; ValueType: string; ValueName: "URL Protocol"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\DMUHTML\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\{#AppExeName},0"
Root: HKA; Subkey: "Software\Classes\DMUHTML\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#AppExeName}"" ""%1"""
Root: HKA; Subkey: "{#RegKey}"; ValueType: string; ValueName: ""; ValueData: "{#AppName}"; Flags: uninsdeletekey
Root: HKA; Subkey: "{#RegKey}\Capabilities"; ValueType: string; ValueName: "ApplicationName"; ValueData: "{#AppName}"
Root: HKA; Subkey: "{#RegKey}\Capabilities"; ValueType: string; ValueName: "ApplicationDescription"; ValueData: "Захищений браузер DMM_Studio Pro"
Root: HKA; Subkey: "{#RegKey}\Capabilities\URLAssociations"; ValueType: string; ValueName: "http"; ValueData: "DMUHTML"
Root: HKA; Subkey: "{#RegKey}\Capabilities\URLAssociations"; ValueType: string; ValueName: "https"; ValueData: "DMUHTML"
Root: HKA; Subkey: "{#RegKey}\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\{#AppExeName},0"
Root: HKA; Subkey: "{#RegKey}\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#AppExeName}"""
Root: HKA; Subkey: "Software\RegisteredApplications"; ValueType: string; ValueName: "DMU Browser"; ValueData: "{#RegKey}\Capabilities"; Flags: uninsdeletevalue

[Run]
Filename: "{app}\{#AppExeName}"; Description: "{cm:LaunchProgram,{#AppName}}"; Flags: postinstall nowait skipifsilent

; Дані користувача (%APPDATA%\DMU\DMU Browser) при видаленні не чіпаються.
