; Installateur Windows de NERA : un seul fichier, sans droits administrateur.
; Il copie le plugin dans le dossier des plugins d'OBS de l'utilisateur.
#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef SourceDir
  #error SourceDir manquant
#endif
#ifndef OutputName
  #define OutputName "NERA-setup"
#endif

[Setup]
AppId={{6B1D5E0C-6B7B-4B8C-9C57-0A1E2D3C4B5A}
AppName=NERA pour OBS
AppVersion={#AppVersion}
AppPublisher=killian-nkounkou
DefaultDirName={userappdata}\obs-studio\plugins\mode-projection
DisableDirPage=yes
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
OutputDir=..\release
OutputBaseFilename={#OutputName}
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
ArchitecturesInstallIn64BitMode=x64
ArchitecturesAllowed=x64
UninstallDisplayName=NERA pour OBS
CloseApplications=no

[Languages]
Name: "french"; MessagesFile: "compiler:Languages\French.isl"
Name: "english"; MessagesFile: "compiler:Default.isl"

[Files]
Source: "{#SourceDir}\mode-projection\*"; DestDir: "{app}"; Excludes: "*.pdb"; Flags: recursesubdirs createallsubdirs ignoreversion

[Code]
function InitializeSetup(): Boolean;
begin
  Result := True;
  if CheckForMutexes('obs-studio') then
    MsgBox('OBS Studio est ouvert. Ferme-le avant de continuer, puis relance OBS une fois NERA installé.' + #13#10 +
           'OBS Studio is running. Close it, then reopen it after the installation.', mbInformation, MB_OK);
end;
