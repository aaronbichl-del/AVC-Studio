; AVC Studio – Installationsprogramm (Inno Setup 6.1 oder neuer)
#ifndef AppVersion
  #define AppVersion "0.1.0"
#endif
#define AppName "AVC Studio"
#define AppExe "AVC Studio.exe"
#ifndef BuildDir
  #define BuildDir "..\build\AVCStudio_artefacts\Release"
#endif
#define SdPluginDir "{userappdata}\Elgato\StreamDeck\Plugins\de.avcstudio.streamdeck.sdPlugin"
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
; das Stream-Deck-Plugin gehört in den Benutzerordner der Stream-Deck-Software, auch bei Installation für alle Benutzer
UsedUserAreasWarning=no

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
en.RunNow=Launch AVC Studio now

[Tasks]
Name: "desktopicon"; Description: "{cm:TaskDesktop}"; GroupDescription: "{cm:GroupExtra}"
Name: "assoc"; Description: "{cm:TaskAssoc}"; GroupDescription: "{cm:GroupExtra}"

[Files]
Source: "{#BuildDir}\{#AppExe}"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#FfmpegBin}\*.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\LICENSE.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\THIRD-PARTY.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\third_party\spout\LICENSE.txt"; DestDir: "{app}\Lizenzen"; DestName: "Spout-LICENSE.txt"; Flags: ignoreversion
Source: "..\third_party\nlohmann\LICENSE.MIT"; DestDir: "{app}\Lizenzen"; DestName: "nlohmann-json-LICENSE.txt"; Flags: ignoreversion
Source: "..\third_party\signalsmith\LICENSE-stretch.txt"; DestDir: "{app}\Lizenzen"; DestName: "Signalsmith-LICENSE.txt"; Flags: ignoreversion
Source: "..\third_party\qrcodegen\LICENSE.txt"; DestDir: "{app}\Lizenzen"; DestName: "QR-Code-generator-LICENSE.txt"; Flags: ignoreversion
Source: "..\resources\fonts\FiraSans-OFL.txt"; DestDir: "{app}\Lizenzen"; DestName: "FiraSans-OFL.txt"; Flags: ignoreversion
Source: "..\resources\fonts\JetBrainsMono-OFL.txt"; DestDir: "{app}\Lizenzen"; DestName: "JetBrainsMono-OFL.txt"; Flags: ignoreversion
Source: "..\docs\LIZENZEN.md"; DestDir: "{app}\Lizenzen"; DestName: "Lizenzuebersicht.md"; Flags: ignoreversion
Source: "..\README.md"; DestDir: "{app}"; DestName: "LIESMICH.md"; Flags: ignoreversion
Source: "Output\AVC-Studio.streamDeckPlugin"; DestDir: "{app}"; Flags: ignoreversion
; Elgato-Stream-Deck-Plugin direkt in den Plugin-Ordner der Stream-Deck-Software (kein Doppelklick, kein „Öffnen mit“ nötig)
Source: "..\streamdeck\de.avcstudio.streamdeck.sdPlugin\*"; DestDir: "{#SdPluginDir}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Dirs]
Name: "{userdocs}\AVC Studio\Workspaces"; Flags: uninsneveruninstall

[Icons]
Name: "{group}\{#AppName}"; Filename: "{app}\{#AppExe}"
Name: "{group}\{#AppName} deinstallieren"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExe}"; Tasks: desktopicon

[Registry]
Root: HKA; Subkey: "Software\Classes\.avcs"; ValueType: string; ValueName: ""; ValueData: "AVCStudio.Workspace"; Flags: uninsdeletevalue; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\AVCStudio.Workspace"; ValueType: string; ValueName: ""; ValueData: "{cm:ProjectType}"; Flags: uninsdeletekey; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\AVCStudio.Workspace\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\{#AppExe},0"; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\AVCStudio.Workspace\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#AppExe}"" ""%1"""; Tasks: assoc

[Run]
Filename: "{app}\{#AppExe}"; Description: "{cm:RunNow}"; Flags: nowait postinstall skipifsilent

[UninstallDelete]
; Protokolle, die die Stream-Deck-Software im Plugin-Ordner anlegt
Type: filesandordirs; Name: "{#SdPluginDir}"

[Code]
var
  StreamDeckWasRunning: Boolean;

function StreamDeckExe: String;
begin
  Result := ExpandConstant('{commonpf64}\Elgato\StreamDeck\StreamDeck.exe');
  if not FileExists(Result) then
    Result := ExpandConstant('{commonpf32}\Elgato\StreamDeck\StreamDeck.exe');
end;

// Stream-Deck-Software schließen, damit das Plugin ersetzt und danach neu geladen wird
procedure CloseStreamDeck;
var
  Code: Integer;
begin
  if Exec(ExpandConstant('{sys}\taskkill.exe'), '/F /T /IM StreamDeck.exe', '', SW_HIDE, ewWaitUntilTerminated, Code) and (Code = 0) then
  begin
    StreamDeckWasRunning := True;
    Sleep(1500);
  end;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := '';
  CloseStreamDeck;
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  Code: Integer;
begin
  // war Stream Deck offen, wieder starten – es lädt das neue Plugin dabei
  if (CurStep = ssPostInstall) and StreamDeckWasRunning and FileExists(StreamDeckExe) then
    ExecAsOriginalUser(StreamDeckExe, '', '', SW_SHOWNORMAL, ewNoWait, Code);
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Code: Integer;
begin
  if CurUninstallStep = usUninstall then CloseStreamDeck;
  if (CurUninstallStep = usPostUninstall) and StreamDeckWasRunning and FileExists(StreamDeckExe) then
    Exec(StreamDeckExe, '', '', SW_SHOWNORMAL, ewNoWait, Code);
end;
