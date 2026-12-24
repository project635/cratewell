; Cratewell Windows installer (Inno Setup 6).
; Built by CI: iscc /DAppVersion=0.9.0 /DBuildDir=..\build installer\Cratewell.iss

#ifndef AppVersion
  #define AppVersion "0.9.0"
#endif
#ifndef BuildDir
  #define BuildDir "..\build"
#endif

[Setup]
AppId={{6C0B4F0E-6F0D-4B5C-9C0A-3E7B1D52A9F4}
AppName=Cratewell
AppVersion={#AppVersion}
AppVerName=Cratewell {#AppVersion}
AppPublisher=LowKei Audio
DefaultDirName={autopf}\LowKei\Cratewell
DefaultGroupName=Cratewell
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
OutputDir=Output
OutputBaseFilename=Cratewell-{#AppVersion}-Windows-Setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
CloseApplications=yes
UninstallDisplayIcon={app}\Cratewell.exe
UninstallDisplayName=Cratewell {#AppVersion}

[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut"; Flags: unchecked

[Files]
Source: "{#BuildDir}\Cratewell_artefacts\Release\Cratewell.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\README.pdf"; DestDir: "{app}"; DestName: "Cratewell User Guide.pdf"; Flags: ignoreversion
Source: "..\ThirdParty\NOTICES.txt"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{group}\Cratewell"; Filename: "{app}\Cratewell.exe"
Name: "{group}\Cratewell User Guide"; Filename: "{app}\Cratewell User Guide.pdf"
Name: "{group}\Uninstall Cratewell"; Filename: "{uninstallexe}"
Name: "{autodesktop}\Cratewell"; Filename: "{app}\Cratewell.exe"; Tasks: desktopicon

[Run]
; runasoriginaluser matters: started as administrator, Windows can block dragging into a DAW.
Filename: "{app}\Cratewell.exe"; Description: "Open Cratewell"; Flags: nowait postinstall skipifsilent runasoriginaluser

; The library in %LOCALAPPDATA%\LowKei Audio\Cratewell is kept on uninstall: it holds favorites and edits.
