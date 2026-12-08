; Inno Setup script for the Windows installer (built by CI: ISCC /DAppVersion=x.y.z).
#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef SourceDir
  #define SourceDir "..\..\build\app\OHMPACKS_artefacts\Release"
#endif

[Setup]
AppId={{6A0F6F2C-4C8E-4C6B-9A63-0B5E3C1D7E11}
AppName=OHMPACKS
AppVersion={#AppVersion}
AppPublisher=OHMPACKS
AppPublisherURL=https://github.com/singpentinkhappy/ohmpacks
DefaultDirName={autopf}\OHMPACKS
DefaultGroupName=OHMPACKS
UninstallDisplayIcon={app}\OHMPACKS.exe
OutputBaseFilename=OHMPACKS-windows-setup
OutputDir=..\..\dist
Compression=lzma2
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequiredOverridesAllowed=dialog
ChangesAssociations=yes
CloseApplications=yes
RestartApplications=no
WizardStyle=modern

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"
Name: "assoc"; Description: "Open .ohm songs with OHMPACKS"; GroupDescription: "File types:"

[Files]
Source: "{#SourceDir}\OHMPACKS.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#SourceDir}\libmp3lame.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#SourceDir}\LAME\*"; DestDir: "{app}\LAME"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#SourceDir}\Sounds\*"; DestDir: "{app}\Sounds"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\OHMPACKS"; Filename: "{app}\OHMPACKS.exe"
Name: "{group}\Uninstall OHMPACKS"; Filename: "{uninstallexe}"
Name: "{autodesktop}\OHMPACKS"; Filename: "{app}\OHMPACKS.exe"; Tasks: desktopicon

[Registry]
Root: HKA; Subkey: "Software\Classes\.ohm\OpenWithProgids"; ValueType: string; ValueName: "OHMPACKS.Song"; ValueData: ""; Flags: uninsdeletevalue; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\OHMPACKS.Song"; ValueType: string; ValueName: ""; ValueData: "OHMPACKS Song"; Flags: uninsdeletekey; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\OHMPACKS.Song\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\OHMPACKS.exe,0"; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\OHMPACKS.Song\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\OHMPACKS.exe"" ""%1"""; Tasks: assoc

[Run]
Filename: "{app}\OHMPACKS.exe"; Description: "{cm:LaunchProgram,OHMPACKS}"; Flags: nowait postinstall skipifsilent
; An update started from inside OHMPACKS runs silently with /relaunch=1 and opens the app again.
Filename: "{app}\OHMPACKS.exe"; Flags: nowait skipifnotsilent; Check: RelaunchWanted

[Code]
function RelaunchWanted: Boolean;
begin
  Result := ExpandConstant('{param:relaunch|0}') = '1';
end;
