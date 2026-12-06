; AVC Studio – Installationsprogramm (Inno Setup 6.1 oder neuer)
#ifndef AppVersion
  #define AppVersion "0.1.0"
#endif
#define AppName "AVC Studio"
#define AppExe "AVC Studio.exe"
#ifndef BuildDir
  #define BuildDir "..\build\AVCStudio_artefacts\Release"
#endif
#ifndef FfmpegBin
  #define FfmpegBin "..\ffmpeg\bin"
#endif

[Setup]
AppId={{4B7D2E61-3A9C-4F15-8C0B-2D7E91A6F3C4}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher=AVC Studio
VersionInfoVersion={#AppVersion}
VersionInfoDescription=AVC Studio Setup
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=Output
OutputBaseFilename=AVC-Studio-Setup
SetupIconFile=..\resources\avcstudio.ico
UninstallDisplayIcon={app}\{#AppExe}
UninstallDisplayName={#AppName}
LicenseFile=..\LICENSE.md
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
MinVersion=10.0
CloseApplications=yes
RestartApplications=no
ChangesAssociations=yes

[Languages]
Name: "de"; MessagesFile: "compiler:Languages\German.isl"
Name: "en"; MessagesFile: "compiler:Default.isl"

[CustomMessages]
de.TaskDesktop=Desktop-Verknüpfung erstellen
en.TaskDesktop=Create a desktop shortcut
de.TaskAssoc=.avcs-Workspaces mit AVC Studio öffnen
en.TaskAssoc=Open .avcs workspaces with AVC Studio
de.GroupExtra=Zusätzliche Optionen:
en.GroupExtra=Additional options:
de.ProjectType=AVC-Studio-Workspace
en.ProjectType=AVC Studio workspace
de.RunNow=AVC Studio jetzt starten
de.TaskStreamDeck=Stream-Deck-Plugin installieren (Elgato Stream Deck)
en.TaskStreamDeck=Install the Stream Deck plugin (Elgato Stream Deck)
de.StreamDeckIcon=Stream-Deck-Plugin installieren
en.StreamDeckIcon=Install Stream Deck plugin
en.RunNow=Launch AVC Studio now

[Tasks]
Name: "desktopicon"; Description: "{cm:TaskDesktop}"; GroupDescription: "{cm:GroupExtra}"
Name: "assoc"; Description: "{cm:TaskAssoc}"; GroupDescription: "{cm:GroupExtra}"
Name: "streamdeck"; Description: "{cm:TaskStreamDeck}"; GroupDescription: "{cm:GroupExtra}"; Flags: unchecked

[Files]
Source: "{#BuildDir}\{#AppExe}"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#FfmpegBin}\*.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\LICENSE.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\THIRD-PARTY.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\third_party\spout\LICENSE.txt"; DestDir: "{app}\Lizenzen"; DestName: "Spout-LICENSE.txt"; Flags: ignoreversion
Source: "..\README.md"; DestDir: "{app}"; DestName: "LIESMICH.md"; Flags: ignoreversion
Source: "Output\AVC-Studio.streamDeckPlugin"; DestDir: "{app}"; Flags: ignoreversion

[Dirs]
Name: "{userdocs}\AVC Studio\Workspaces"; Flags: uninsneveruninstall

[Icons]
Name: "{group}\{#AppName}"; Filename: "{app}\{#AppExe}"
Name: "{group}\{#AppName} deinstallieren"; Filename: "{uninstallexe}"
Name: "{group}\{cm:StreamDeckIcon}"; Filename: "{app}\AVC-Studio.streamDeckPlugin"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExe}"; Tasks: desktopicon

[Registry]
Root: HKA; Subkey: "Software\Classes\.avcs"; ValueType: string; ValueName: ""; ValueData: "AVCStudio.Workspace"; Flags: uninsdeletevalue; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\AVCStudio.Workspace"; ValueType: string; ValueName: ""; ValueData: "{cm:ProjectType}"; Flags: uninsdeletekey; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\AVCStudio.Workspace\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\{#AppExe},0"; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\AVCStudio.Workspace\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#AppExe}"" ""%1"""; Tasks: assoc

[Run]
Filename: "{app}\AVC-Studio.streamDeckPlugin"; Flags: shellexec nowait skipifsilent; Tasks: streamdeck
Filename: "{app}\{#AppExe}"; Description: "{cm:RunNow}"; Flags: nowait postinstall skipifsilent
