; Inno Setup script. Build with: iscc /DVersion=x.y.z /DSrc=<artefacts\Release> installer\windows.iss
[Setup]
AppId={{6B2F7C1E-51F0-4C0B-9B63-5D2A7E0C9A41}
AppName=VXAmp
AppVersion={#Version}
AppPublisher=VXAmp
DefaultDirName={autopf}\VXAmp
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
OutputDir=..\dist
OutputBaseFilename=VXAmp-{#Version}-Windows-x64-Setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
UninstallDisplayIcon={app}\VXAmp.exe
[Types]
Name: "full"; Description: "App and VST3 plugin"
Name: "custom"; Description: "Choose"; Flags: iscustom
[Components]
Name: "app"; Description: "Standalone app"; Types: full
Name: "vst3"; Description: "VST3 plugin"; Types: full
[Files]
Source: "{#Src}\Standalone\VXAmp.exe"; DestDir: "{app}"; Components: app; Flags: ignoreversion
Source: "{#Src}\VST3\VXAmp.vst3\*"; DestDir: "{commoncf64}\VST3\VXAmp.vst3"; Components: vst3; Flags: ignoreversion recursesubdirs
[Icons]
Name: "{autoprograms}\VXAmp"; Filename: "{app}\VXAmp.exe"; Components: app
[Run]
Filename: "{app}\VXAmp.exe"; Description: "Start VXAmp"; Flags: nowait postinstall skipifsilent; Components: app
