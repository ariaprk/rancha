; Inno Setup script for the Rancha Windows installer.
; Built in the release workflow with:
;   ISCC.exe /DAppVersion=<version> /DSourceDir=<stage\win> /DIconFile=<rancha.ico> /DOutputDir=<repo> packaging\windows\rancha.iss
; The output is Rancha-<version>-windows-setup.exe.

#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef SourceDir
  #define SourceDir "..\..\stage\win"
#endif
#ifndef IconFile
  #define IconFile "..\..\app\assets\icons\rancha.ico"
#endif
#ifndef OutputDir
  #define OutputDir "..\.."
#endif

[Setup]
; Stable app id so later setups upgrade this installation in place.
AppId={{8F3C2A6E-5B7D-4E91-A2C4-9D6B1F0E7A35}
AppName=Rancha
AppVersion={#AppVersion}
AppVerName=Rancha {#AppVersion}
AppPublisher=Aria Sama
DefaultDirName={autopf}\Rancha
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir={#OutputDir}
OutputBaseFilename=Rancha-{#AppVersion}-windows-setup
SetupIconFile={#IconFile}
UninstallDisplayIcon={app}\rancha.exe
Compression=lzma2/fast
SolidCompression=yes
WizardStyle=modern
ChangesAssociations=no
DisableWelcomePage=no

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\Rancha"; Filename: "{app}\rancha.exe"
Name: "{autodesktop}\Rancha"; Filename: "{app}\rancha.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\rancha.exe"; Description: "{cm:LaunchProgram,Rancha}"; Flags: nowait postinstall skipifsilent
