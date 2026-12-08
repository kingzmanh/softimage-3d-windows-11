; Softimage|3D 3.7 on Windows 11 - installer
; Build: python build.py installer   (output: installer\Output\Softimage3D-Win11-Setup.exe)
; You supply your own Softimage|3D 3.7 NT installation folder (with its licence); setup
; copies it to C:\SOFT3D_3.7 (the path Softimage's own files use) and adds the
; Windows 11 layer. No Softimage files are in this installer.
; Silent install: Softimage3D-Win11-Setup.exe /VERYSILENT /SRC="D:\backup\SOFT3D_3.7"

#define AppName "Softimage 3D for Windows 11"
#define AppVersion "1.0"

[Setup]
AppId={{3C1F7A20-5E4B-4D6A-9B1E-50F73D370001}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher=kingzmanh
DefaultDirName=C:\SOFT3D_3.7
DefaultGroupName=Softimage 3D
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
OutputBaseFilename=Softimage3D-Win11-Setup
SetupIconFile=..\src\softimage3d.ico
UninstallDisplayIcon={app}\3D\bin\soft.exe
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
DisableProgramGroupPage=yes
DirExistsWarning=no

[Tasks]
Name: desktopicon; Description: "Create a desktop shortcut"; GroupDescription: "Shortcuts:"

[Files]
; your own Softimage folder (skipped when it already is the install folder)
Source: "{code:SrcDir}\*"; DestDir: "{app}"; Flags: external recursesubdirs createallsubdirs skipifsourcedoesntexist; Check: NeedCopy
; the Windows 11 layer
Source: "..\build\version.dll"; DestDir: "{app}\3D\bin"; Flags: ignoreversion
Source: "..\build\si3dhk.ini"; DestDir: "{app}\3D\bin"; Flags: onlyifdoesntexist uninsneveruninstall
Source: "..\build\Softimage 3D.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\README.md"; DestDir: "{app}"; DestName: "README - Windows 11.md"; Flags: ignoreversion

[Icons]
; shortcuts show Softimage's own icon, taken from your soft.exe
Name: "{group}\Softimage 3D"; Filename: "{app}\Softimage 3D.exe"; IconFilename: "{app}\3D\bin\soft.exe"
Name: "{group}\Read me (Windows 11)"; Filename: "{app}\README - Windows 11.md"
Name: "{group}\Uninstall"; Filename: "{uninstallexe}"
Name: "{autodesktop}\Softimage 3D"; Filename: "{app}\Softimage 3D.exe"; IconFilename: "{app}\3D\bin\soft.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\Softimage 3D.exe"; Description: "Start Softimage 3D now"; Flags: nowait postinstall skipifsilent

[Code]
function GetFileAttributes(lpFileName: String): DWORD;
  external 'GetFileAttributesW@kernel32.dll stdcall';
function SHDefExtractIcon(pszIconFile: String; iIndex: Integer; uFlags: UINT;
  var phiconLarge: LongWord; var phiconSmall: LongWord; nIconSize: UINT): Integer;
  external 'SHDefExtractIconW@shell32.dll stdcall';
function GetWindow(hWnd: HWND; uCmd: UINT): HWND;
  external 'GetWindow@user32.dll stdcall';
function DrawIconEx(hdc: LongWord; xLeft, yTop: Integer; hIcon: LongWord; cxWidth, cyWidth: Integer;
  istepIfAniCur: UINT; hbrFlickerFreeDraw: LongWord; diFlags: UINT): BOOL;
  external 'DrawIconEx@user32.dll stdcall';

var
  SrcPage: TInputDirWizardPage;
  IconDone: String;

{ Show Softimage's own icon (from the user's soft.exe; no Softimage art ships with us)
  on a setup/uninstall window: title bar, taskbar and the small picture top right. }
procedure UseSoftIcon(Form: TSetupForm; Pic: TBitmapImage; Panel: TPanel; SoftExe: String);
var
  Big, Small, Owner: LongWord;
  Bmp: TBitmap;
begin
  if (SoftExe = IconDone) or not FileExists(SoftExe) then Exit;
  Big := 0; Small := 0;
  if SHDefExtractIcon(SoftExe, 0, 0, Big, Small, (16 shl 16) or 32) <> 0 then Exit;
  if (Big = 0) or (Small = 0) then Exit;
  IconDone := SoftExe;
  SendMessage(Form.Handle, $80, 1, Big);     { WM_SETICON, ICON_BIG }
  SendMessage(Form.Handle, $80, 0, Small);   { WM_SETICON, ICON_SMALL }
  Owner := GetWindow(Form.Handle, 4);        { GW_OWNER: Inno's hidden application window }
  if Owner <> 0 then
  begin
    SendMessage(Owner, $80, 1, Big);
    SendMessage(Owner, $80, 0, Small);
  end;
  Bmp := TBitmap.Create;
  try
    Bmp.Width := 32;
    Bmp.Height := 32;
    Bmp.Canvas.Brush.Color := Panel.Color;
    Bmp.Canvas.Pen.Color := Panel.Color;
    Bmp.Canvas.Rectangle(0, 0, 32, 32);
    DrawIconEx(Bmp.Canvas.Handle, 0, 0, Big, 32, 32, 0, 0, 3);
    Pic.Stretch := False;
    Pic.Center := True;
    Pic.Bitmap := Bmp;
  finally
    Bmp.Free;
  end;
  Log('Softimage icon set from ' + SoftExe);
end;

procedure WizardSoftIcon(Dir: String);
begin
  UseSoftIcon(WizardForm, WizardForm.WizardSmallBitmapImage, WizardForm.MainPanel,
              RemoveBackslashUnlessRoot(Dir) + '\3D\bin\soft.exe');
end;

procedure InitializeUninstallProgressForm;
begin
  UseSoftIcon(UninstallProgressForm, UninstallProgressForm.WizardSmallBitmapImage,
              UninstallProgressForm.MainPanel, ExpandConstant('{app}\3D\bin\soft.exe'));
end;

function NormDir(S: String): String;
begin
  Result := Lowercase(RemoveBackslashUnlessRoot(ExpandFileName(S)));
end;

function SrcDir(Param: String): String;
begin
  Result := RemoveBackslashUnlessRoot(SrcPage.Values[0]);
end;

function NeedCopy: Boolean;
begin
  Result := NormDir(SrcPage.Values[0]) <> NormDir(ExpandConstant('{app}'));
end;

procedure InitializeWizard;
var
  Def: String;
begin
  SrcPage := CreateInputDirPage(wpWelcome,
    'Your Softimage|3D 3.7', 'Where is your Softimage|3D 3.7 NT installation?',
    'Pick the SOFT3D_3.7 folder copied from the Windows NT/2000/XP computer (or virtual machine) ' +
    'where Softimage|3D 3.7 was installed. It must contain 3D\bin\soft.exe and its licence ' +
    '(flexlm\licenses\license.dat).' + #13#10#13#10 +
    'Setup copies it to the folder chosen on the next page (normally C:\SOFT3D_3.7, the path ' +
    'Softimage''s own files use). If it already is that folder, nothing is copied.',
    False, '');
  SrcPage.Add('Softimage|3D 3.7 folder:');
  Def := ExpandConstant('{param:SRC|}');
  if (Def = '') and DirExists('C:\SOFT3D_3.7\3D\bin') then
    Def := 'C:\SOFT3D_3.7';
  SrcPage.Values[0] := Def;
  if Def <> '' then
    WizardSoftIcon(Def);
end;

function NextButtonClick(CurPageID: Integer): Boolean;
var
  S: String;
begin
  Result := True;
  if CurPageID = SrcPage.ID then
  begin
    S := RemoveBackslashUnlessRoot(SrcPage.Values[0]);
    if not FileExists(S + '\3D\bin\soft.exe') then
    begin
      MsgBox('No Softimage|3D found there: ' + S + '\3D\bin\soft.exe is missing.', mbError, MB_OK);
      Result := False;
    end
    else if not FileExists(S + '\flexlm\bin\lmgrd.exe') then
    begin
      MsgBox('This Softimage folder has no flexlm\bin\lmgrd.exe (the licence manager). ' +
             'Copy the whole SOFT3D_3.7 folder from the old computer.', mbError, MB_OK);
      Result := False;
    end
    else if (GetFileAttributes(S) <> $FFFFFFFF) and ((GetFileAttributes(S) and $400) <> 0) and
            (NormDir(S) <> NormDir(WizardDirValue)) then
    begin
      MsgBox(S + ' is a link to another folder. Please pick the folder it points to.', mbError, MB_OK);
      Result := False;
    end
    else if not FileExists(S + '\flexlm\licenses\license.dat') then
      Result := MsgBox('No licence file (flexlm\licenses\license.dat) found in this folder. ' +
                       'Softimage will not start without a valid licence. Continue anyway?',
                       mbConfirmation, MB_YESNO) = IDYES;
    if Result then
      WizardSoftIcon(S);
  end;
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  RC: Integer;
  Dir: String;
begin
  { give the launcher the icon of the user's own soft.exe (no Softimage art ships with us) }
  if CurStep = ssPostInstall then
  begin
    Dir := ExpandConstant('{app}');
    if Exec(Dir + '\Softimage 3D.exe',
            '--icon-from "' + Dir + '\3D\bin\soft.exe" "' + Dir + '\Softimage 3D.new.exe"',
            Dir, SW_HIDE, ewWaitUntilTerminated, RC) and (RC = 0) then
    begin
      if DeleteFile(Dir + '\Softimage 3D.exe') then
        RenameFile(Dir + '\Softimage 3D.new.exe', Dir + '\Softimage 3D.exe');
    end;
    DeleteFile(Dir + '\Softimage 3D.new.exe');
  end;
end;

function ShouldSkipPage(PageID: Integer): Boolean;
begin
  Result := (PageID = SrcPage.ID) and WizardSilent;
end;
