#ifndef AppVersion
  #define AppVersion "0.2.2"
#endif
#define RepoRoot AddBackslash(SourcePath) + ".."

[Setup]
AppId={{FC777B63-3C0A-4B29-9E05-817D50AA8BA9}
AppName=WSM
AppVersion={#AppVersion}
AppPublisher=mxhm11cr
DefaultDirName={localappdata}\Programs\WSM
DefaultGroupName=WSM
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir={#RepoRoot}\dist
OutputBaseFilename=WSM-Setup-{#AppVersion}
SetupIconFile={#RepoRoot}\assets\brand\wsm.ico
UninstallDisplayIcon={app}\bin\WsmManager.exe
Compression=lzma2/fast
SolidCompression=yes
WizardStyle=modern

[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut"; GroupDescription: "Additional shortcuts:"; Flags: unchecked

[Files]
Source: "{#RepoRoot}\dist\WSM-{#AppVersion}-win64\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\WSM"; Filename: "{app}\bin\WsmManager.exe"; WorkingDir: "{app}\bin"
Name: "{autodesktop}\WSM"; Filename: "{app}\bin\WsmManager.exe"; WorkingDir: "{app}\bin"; Tasks: desktopicon

[Run]
Filename: "{app}\bin\WsmManager.exe"; Description: "Launch WSM"; Flags: nowait postinstall skipifsilent unchecked
