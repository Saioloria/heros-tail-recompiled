; The Windows installer, built by Inno Setup from the folder tools/package.py made:
;   ISCC /DVersion=v0.1.0 /DSource=dist\heros-tail-recompiled /DOutput=dist installer.iss
; Per user without administrator rights, in English or German after the Windows display language; uninstalling asks
; before it deletes the saved games.
#ifndef Version
  #define Version "dev"
#endif
#ifndef Source
  #define Source "..\..\dist\heros-tail-recompiled"
#endif
#ifndef Output
  #define Output "..\..\dist"
#endif
#define Title "Hero's Tail Recompiled"
; What the user folder is called (runtime/options.c), and the program's own: Windows shows the title elsewhere.
#define Folder "Heros Tail Recompiled"
#define Program "heros-tail-recompiled.exe"
#define Page "https://github.com/fthomys/heros-tail-recompiled"

[Setup]
AppId={{2D7B1B54-9E0C-4C1F-8A5E-61F0A3C7D2B9}
AppName={#Title}
AppVersion={#Version}
AppVerName={#Title} {#Version}
AppPublisher={#Title}
AppPublisherURL={#Page}
AppSupportURL={#Page}/issues
DefaultDirName={autopf}\{#Folder}
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=commandline
ShowLanguageDialog=auto
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir={#Output}
OutputBaseFilename=heros-tail-recompiled-{#Version}-windows-x86_64-setup
UninstallDisplayIcon={app}\{#Program}
Compression=lzma2
SolidCompression=yes
WizardStyle=modern

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"
Name: "de"; MessagesFile: "compiler:Languages\German.isl"

[CustomMessages]
en.DeleteData=Also delete the saved games, the settings and the translated discs of {#Title}?%n%n%1%n%nKeep them if you want to play on after reinstalling.
de.DeleteData=Auch die Spielstände, die Einstellungen und die übersetzten Discs von {#Title} löschen?%n%n%1%n%nBehalte sie, wenn du nach einer Neuinstallation weiterspielen willst.

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[InstallDelete]
; What an older version had and this one does not would stay beside it.
Type: filesandordirs; Name: "{app}\translator"

[Files]
Source: "{#Source}\*"; DestDir: "{app}"; Flags: recursesubdirs createallsubdirs ignoreversion

[Icons]
Name: "{autoprograms}\{#Title}"; Filename: "{app}\{#Program}"
Name: "{autodesktop}\{#Title}"; Filename: "{app}\{#Program}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#Program}"; Description: "{cm:LaunchProgram,{#Title}}"; Flags: nowait postinstall skipifsilent

[Code]
// A silent uninstall keeps them, since nobody was asked.
procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Data: String;
begin
  if CurUninstallStep <> usPostUninstall then
    Exit;
  Data := ExpandConstant('{localappdata}\{#Folder}');
  if DirExists(Data) and not UninstallSilent and
     (MsgBox(FmtMessage(CustomMessage('DeleteData'), [Data]), mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES) then
    DelTree(Data, True, True, True);
end;
