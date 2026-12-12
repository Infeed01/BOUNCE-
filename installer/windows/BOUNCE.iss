; Installer Windows di BOUNCE (Inno Setup 6). Compilato dalla CI: iscc /DAPPVER=x.y.z /DSRC=<cartella con BOUNCE.vst3> BOUNCE.iss
#ifndef APPVER
  #define APPVER "0.0.0"
#endif
#ifndef SRC
  #define SRC "..\..\dist"
#endif

[Setup]
AppId={{8C1E2B4A-6F3D-4E2B-9B1A-B0C0E0F1A2B3}
AppName=BOUNCE
AppVersion={#APPVER}
AppVerName=BOUNCE {#APPVER}
AppPublisher=INFEED
DefaultDirName={commoncf64}\VST3
DisableDirPage=yes
DisableProgramGroupPage=yes
DirExistsWarning=no
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
UsedUserAreasWarning=no
OutputBaseFilename=BOUNCE-{#APPVER}-Windows-Installer
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
UninstallDisplayName=BOUNCE {#APPVER} (INFEED)
UninstallFilesDir={commonappdata}\INFEED\BOUNCE\uninstall

[Messages]
WelcomeLabel2=This will install BOUNCE {#APPVER} by INFEED (VST3) on your computer.%n%nThe plugin goes into Common Files\VST3, and the folder for your presets is created in Music\INFEED\BOUNCE\Presets.%n%nClose your DAW before continuing.

[Files]
Source: "{#SRC}\BOUNCE.vst3\*"; DestDir: "{commoncf64}\VST3\BOUNCE.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs

[Dirs]
; cartella dei preset dell'utente (la stessa che usa il plugin); non viene cancellata disinstallando
Name: "{code:MusicDir}\INFEED\BOUNCE\Presets"; Flags: uninsneveruninstall

[Code]
// la cartella Musica dell'utente (anche se spostata, ad esempio in OneDrive); il plugin la crea comunque al primo avvio
function MusicDir(Param: String): String;
begin
  if not RegQueryStringValue(HKCU, 'Software\Microsoft\Windows\CurrentVersion\Explorer\Shell Folders', 'My Music', Result) or (Result = '') then
    Result := ExpandConstant('{%USERPROFILE}') + '\Music';
end;
