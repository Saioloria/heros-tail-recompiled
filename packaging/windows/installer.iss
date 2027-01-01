; The Windows installer, built by Inno Setup from the folder tools/package.py made:
;   ISCC /DVersion=v0.1.0 /DSource=dist\heros-tail-recompiled /DOutput=dist installer.iss
; Per user without administrator rights, in English or German after the Windows display language; uninstalling asks
; before it deletes the saved games.
;
; It looks like the launcher: the valley is withered at first, wakes up as the installation goes on, and its gate is
; open at the end. The pictures are made by tools/package_art.py.
#if VER < EncodeVer(6, 7, 0)
  #error Inno Setup 6.7 or newer is needed: pictures behind the pages came with it
#endif
#ifndef Version
  #define Version "dev"
#endif
#ifndef Source
  #define Source "..\..\dist\heros-tail-recompiled"
#endif
#ifndef Output
  #define Output "..\..\dist"
#endif
; Windows wants numbers; only a release has them.
#if Copy(Version, 1, 1) == "v"
  #define Numbers Copy(Version, 2, (Pos("-", Version) ? Pos("-", Version) : Len(Version) + 1) - 2)
#else
  #define Numbers "0.0.0"
#endif
#define Title "Hero's Tail Recompiled"
; The user folder is called like this too (runtime/options.c).
#define Folder "Heros Tail Recompiled"
#define Program "heros-tail-recompiled.exe"
#define Page "https://github.com/fthomys/heros-tail-recompiled"
; As many as tools/package_art.py makes.
#define WakeSteps 15

[Setup]
AppId={{2D7B1B54-9E0C-4C1F-8A5E-61F0A3C7D2B9}
AppName={#Title}
AppVersion={#Version}
AppVerName={#Title} {#Version}
AppPublisher={#Title}
AppPublisherURL={#Page}
VersionInfoVersion={#Numbers}
VersionInfoTextVersion={#Version}
VersionInfoProductTextVersion={#Version}
AppSupportURL={#Page}/issues
DefaultDirName={autopf}\{#Folder}
DisableProgramGroupPage=yes
DisableWelcomePage=no
DisableReadyPage=yes
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=commandline
ShowLanguageDialog=auto
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir={#Output}
OutputBaseFilename=heros-tail-recompiled-{#Version}-windows-x86_64-setup
SetupIconFile=..\..\assets\icon\icon.ico
UninstallDisplayIcon={app}\{#Program}
Compression=lzma2
SolidCompression=yes
WizardStyle=modern dark windows11 hidebevels
WizardBackImageFile=..\..\assets\package\installer-start.png
WizardBackColor=#1a0a29
WizardImageFile=
WizardSmallImageFile=

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"
Name: "de"; MessagesFile: "compiler:Languages\German.isl"

[Messages]
en.WelcomeLabel1=The valley is asleep
de.WelcomeLabel1=Das Tal schläft noch
en.WelcomeLabel2=Installs {#Title} on this PC and wakes it up.%n%nTo play, you need an image of your own Xbox disc. The game is not included.
de.WelcomeLabel2=Installiert {#Title} auf diesem PC und weckt es auf.%n%nZum Spielen brauchst du ein Image deiner eigenen Xbox-Disc. Das Spiel ist nicht dabei.
en.ClickNext=
de.ClickNext=
en.SelectDirLabel3={#Title} goes into this folder.
de.SelectDirLabel3={#Title} kommt in diesen Ordner.
en.SelectDirBrowseLabel=
de.SelectDirBrowseLabel=
en.DiskSpaceMBLabel=Needs [mb] MB of disk space.
de.DiskSpaceMBLabel=Braucht [mb] MB Speicherplatz.
en.SelectTasksLabel2=
de.SelectTasksLabel2=
en.WizardSelectDir=Where to?
de.WizardSelectDir=Wohin?
en.WizardSelectTasks=Shortcut
de.WizardSelectTasks=Verknüpfung
en.WizardInstalling=
de.WizardInstalling=
en.InstallingLabel=
de.InstallingLabel=
en.FinishedHeadingLabel=The valley is awake!
de.FinishedHeadingLabel=Das Tal ist wach!
en.FinishedLabel=Next, choose your disc image in the launcher.
en.FinishedLabelNoIcons=Next, choose your disc image in the launcher.
de.FinishedLabel=Wähle als Nächstes im Launcher das Image deiner Disc.
de.FinishedLabelNoIcons=Wähle als Nächstes im Launcher das Image deiner Disc.
en.ClickFinish=
de.ClickFinish=

[CustomMessages]
en.Waking=Waking up, %1%%
de.Waking=Wacht auf, %1 %%
en.Start=Start it now
de.Start=Jetzt starten
en.DeleteData=Also delete the saved games, the settings and the translated discs of {#Title}?%n%n%1%n%nKeep them if you want to play on after reinstalling.
de.DeleteData=Auch die Spielstände, die Einstellungen und die übersetzten Discs von {#Title} löschen?%n%n%1%n%nBehalte sie, wenn du nach einer Neuinstallation weiterspielen willst.

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[InstallDelete]
; What an older version had and this one does not would stay beside it.
Type: filesandordirs; Name: "{app}\translator"

[Files]
; First, or the whole program would be unpacked before the window opens.
Source: "..\..\assets\package\installer-*.png"; Flags: dontcopy noencryption
Source: "..\..\third_party\fonts\menu.ttf"; Flags: dontcopy noencryption
Source: "{#Source}\*"; DestDir: "{app}"; Flags: recursesubdirs createallsubdirs ignoreversion

[Icons]
Name: "{autoprograms}\{#Title}"; Filename: "{app}\{#Program}"
; Windows puts a new shortcut into the first free place of the desktop, so one that is there stays as it is.
Name: "{autodesktop}\{#Title}"; Filename: "{app}\{#Program}"; Tasks: desktopicon; Check: NeedsDesktopIcon

[Run]
Filename: "{app}\{#Program}"; Description: "{cm:Start}"; Flags: nowait postinstall skipifsilent
; The launcher puts a new version over itself silently and comes back with it.
Filename: "{app}\{#Program}"; Flags: nowait runasoriginaluser; Check: ComesBack

[Code]
function ComesBack: Boolean;
begin
  Result := WizardSilent and (ExpandConstant('{param:RELAUNCH|0}') = '1');
end;

// Also when the program moved to another folder, as the old one would lead nowhere.
function NeedsDesktopIcon: Boolean;
begin
  Result := not FileExists(ExpandConstant('{autodesktop}\{#StringChange(Title, "'", "''")}.lnk')) or
            (CompareText(RemoveBackslash(WizardForm.PrevAppDir), RemoveBackslash(ExpandConstant('{app}'))) <> 0);
end;

const
  White = $FFFFFF;
  Gold = $4DCCFF;
  // Windows' LB_GETITEMHEIGHT.
  GetItemHeight = $1A1;
  // The size the pictures are made for.
  PageWidth = 596;
  PageHeight = 432;
  // The pictures: the first page, behind the others, the last one, and then those of the valley waking up.
  AtStart = 0;
  AtPage = 1;
  AtEnd = 2;
  Waking = 3;

var
  Valley: array[0..{#WakeSteps + 2}] of TPngImage;
  Percent: TNewStaticText;
  Shown, Step: Integer;

function AddFontResourceEx(Name: String; Flags, Reserved: Cardinal): Integer;
  external 'AddFontResourceExW@gdi32.dll stdcall';

function X(Value: Integer): Integer;
begin
  Result := Value * WizardForm.ClientWidth div PageWidth;
end;

function Y(Value: Integer): Integer;
begin
  Result := Value * WizardForm.ClientHeight div PageHeight;
end;

procedure ShowValley(Which: Integer);
var
  Name: String;
  Picture: TPngImage;
begin
  if Valley[Which] = nil then begin
    case Which of
      AtStart: Name := 'start';
      AtPage: Name := 'page';
      AtEnd: Name := 'end';
    else
      Name := Format('wake-%.2d', [Which - Waking + 1]);
    end;
    Valley[Which] := TPngImage.Create;
    Valley[Which].LoadFromFile(ExpandConstant('{tmp}\installer-') + Name + '.png');
  end;
  Picture := Valley[Which];
  WizardSetBackImage([Picture], True, True, 255);
end;

procedure Place(Control: TControl; Left, Top, Width, Height: Integer);
begin
  Control.SetBounds(X(Left), Y(Top), X(Width), Y(Height));
end;

procedure Write(Control: TNewStaticText; Size, Colour: Integer);
begin
  Control.Font.Name := 'Galindo';
  Control.Font.Style := [];
  Control.Font.Size := Size;
  // Else the style of the window decides about the colour.
  Control.StyleElements := [seClient, seBorder];
  Control.Font.Color := Colour;
end;

procedure ShowPercent(Value: Integer);
begin
  Shown := Value;
  Percent.Caption := FmtMessage(CustomMessage('Waking'), [IntToStr(Value)]);
  // In the middle of its box, which is below the gate.
  Percent.Left := X(298) - Percent.Width div 2;
end;

procedure InitializeWizard;
begin
  // For this process only; nothing is installed.
  ExtractTemporaryFile('menu.ttf');
  AddFontResourceEx(ExpandConstant('{tmp}\menu.ttf'), $10, 0);
  // All of them now: nothing can be unpacked while the files are being installed.
  ExtractTemporaryFiles('{tmp}\installer-*.png');

  with WizardForm do begin
    Write(WelcomeLabel1, 14, Gold);
    Place(WelcomeLabel1, 38, 164, 216, 26);
    Write(WelcomeLabel2, 10, White);
    Place(WelcomeLabel2, 38, 198, 212, 150);
    Write(FinishedHeadingLabel, 14, Gold);
    Place(FinishedHeadingLabel, 38, 164, 216, 26);
    Write(FinishedLabel, 10, White);

    Place(MainPanel, 0, 54, PageWidth, 48);
    Write(PageNameLabel, 16, Gold);
    Place(PageNameLabel, 40, 12, 500, 30);
    PageDescriptionLabel.Visible := False;
    Place(InnerNotebook, 40, 108, PageWidth - 80, 262);
    Write(SelectDirLabel, 10, White);
    Place(SelectDirLabel, 0, 0, 500, 24);
    SelectDirBitmapImage.Visible := False;
    SelectDirBrowseLabel.Visible := False;
    DirEdit.Top := Y(38);
    DirBrowseButton.Top := DirEdit.Top + (DirEdit.Height - DirBrowseButton.Height) div 2;
    Write(DiskSpaceLabel, 10, White);
    DiskSpaceLabel.Top := DirEdit.Top + DirEdit.Height + Y(18);
    DiskSpaceLabel.Height := Y(24);
    SelectTasksLabel.Visible := False;
    TasksList.Top := 0;
    TasksList.Font.Name := 'Galindo';
    TasksList.Font.Size := 10;
    RunList.Font.Name := 'Galindo';
    RunList.Font.Size := 10;

    ProgressGauge.Visible := False;
    StatusLabel.Visible := False;
    FilenameLabel.Visible := False;
    Percent := TNewStaticText.Create(WizardForm);
    Percent.Parent := InstallingPage;
    Write(Percent, 11, White);
    Percent.Top := Y(227);
    ShowPercent(0);
  end;
end;

procedure CurPageChanged(Page: Integer);
begin
  case Page of
    wpWelcome: ShowValley(AtStart);
    wpInstalling: ShowValley(Waking);
    wpFinished: ShowValley(AtEnd);
  else
    ShowValley(AtPage);
  end;
  if Page = wpSelectTasks then
    WizardForm.NextButton.Caption := SetupMessage(msgButtonInstall)
  else if Page = wpFinished then begin
    // Only now: Setup changes both while it fills the page, and the text would cover the list.
    Place(WizardForm.FinishedLabel, 38, 198, 212, 76);
    // No higher than its entries: the empty part of a list shows the wrong piece of the picture.
    Place(WizardForm.RunList, 36, 288, 214, 50);
    WizardForm.RunList.Height := WizardForm.RunList.Items.Count * SendMessage(WizardForm.RunList.Handle, GetItemHeight, 0, 0);
    WizardForm.NextButton.Left := WizardForm.CancelButton.Left + WizardForm.CancelButton.Width - WizardForm.NextButton.Width;
  end else
    WizardForm.NextButton.Caption := SetupMessage(msgButtonNext);
end;

// Each change of the text or the picture paints the page again, so there is one only when something is to be seen.
procedure CurInstallProgressChanged(Done, All: Integer);
var
  Wanted: Integer;
begin
  if All <= 0 then
    Exit;
  Wanted := Trunc(1.0 * ({#WakeSteps} - 1) * Done / All);
  if Wanted > Step then begin
    Step := Wanted;
    ShowValley(Waking + Step);
  end;
  Wanted := Trunc(100.0 * Done / All);
  if Wanted <> Shown then
    ShowPercent(Wanted);
end;

// A silent uninstall keeps them, since nobody was asked.
procedure AskForData(Data: String);
begin
  if DirExists(Data) and not UninstallSilent and
     (MsgBox(FmtMessage(CustomMessage('DeleteData'), [Data]), mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES) then
    DelTree(Data, True, True, True);
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep <> usPostUninstall then
    Exit;
  AskForData(ExpandConstant('{localappdata}\{#Folder}'));
  // Where they are once the launcher's switch "Portable" is on (runtime/folders.c).
  AskForData(ExpandConstant('{app}\portable'));
  // Only when nothing is left in it.
  RemoveDir(ExpandConstant('{app}'));
end;
