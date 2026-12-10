; Inno Setup script -> produces Output\GhostKit-Setup.exe (https://jrsoftware.org/isinfo.php)
[Setup]
AppName=GhostKit
AppVersion=1.0.0
AppPublisher=GhostKit
DefaultDirName={autopf}\GhostKit
DisableDirPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputBaseFilename=GhostKit-Setup
Compression=lzma
SolidCompression=yes

[Files]
Source: "build\GhostKit_artefacts\Release\VST3\GhostKit.vst3\*"; DestDir: "{commoncf64}\VST3\GhostKit.vst3"; Flags: recursesubdirs ignoreversion
Source: "build\GhostKit_artefacts\Release\Standalone\GhostKit.exe"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\GhostKit (Standalone)"; Filename: "{app}\GhostKit.exe"
