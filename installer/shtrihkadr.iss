; Установщик «Штрихкадра» для текущего пользователя: без сети, прав администратора и перезагрузки.
; Сборка: scripts\build-installer.ps1 (передаёт AppVersion, SourceDir и CheckExe).
#ifndef AppVersion
  #error Запускайте scripts\build-installer.ps1
#endif
#define AppName "Штрихкадр"
#define AppExe "Shtrihkadr.exe"
#define AppKey "{9B1F7C52-6A0E-4D1B-9C53-2F6A8D7E41C3}"

[Setup]
AppId={{#AppKey}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher={#AppName}
AppComments=Запись экрана и снимки с разметкой
VersionInfoVersion={#AppVersion}
VersionInfoDescription=Установка «{#AppName}»
PrivilegesRequired=lowest
DefaultDirName={userpf}\Shtrihkadr
DisableProgramGroupPage=yes
DisableDirPage=auto
DisableReadyPage=yes
ArchitecturesInstallIn64BitMode=x64compatible
; Свои проверки ниже объясняют причину и способ исправления, поэтому стандартные отказы не нужны.
CloseApplications=no
RestartApplications=no
OutputDir=..\build\installer
OutputBaseFilename=Shtrihkadr-Setup-{#AppVersion}-x64
SetupIconFile=..\assets\windows\shtrihkadr.ico
UninstallDisplayIcon={app}\{#AppExe}
UninstallDisplayName={#AppName}
WizardStyle=modern dynamic
WizardImageFile=images\wizard-light.png
WizardImageFileDynamicDark=images\wizard-dark.png
WizardSmallImageFile=..\assets\png\mark-256.png
WizardSmallImageFileDynamicDark=..\assets\png\mark-256.png
Compression=lzma2/ultra64
SolidCompression=yes
ShowLanguageDialog=no

[Languages]
Name: "ru"; MessagesFile: "compiler:Languages\Russian.isl"

[Tasks]
Name: "startup"; Description: "Запускать при входе в Windows"
Name: "topmost"; Description: "Показывать панель поверх окон"

[Files]
Source: "{#CheckExe}"; Flags: dontcopy
Source: "{#SourceDir}\*"; DestDir: "{app}"; Excludes: "*.pdb,*.lib,*.exp,*.ilk"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{userprograms}\{#AppName}"; Filename: "{app}\{#AppExe}"; Comment: "Запись экрана и снимки с разметкой"

[Registry]
; Обновление не возвращает автозапуск, который пользователь отключил.
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "Shtrihkadr"; ValueData: """{app}\{#AppExe}"" --login"; Tasks: startup; Check: IsFirstInstall

[Run]
Filename: "{app}\{#AppExe}"; Description: "Открыть {#AppName}"; Flags: postinstall nowait skipifsilent

[Code]
const
  RecordingMutex = 'Local\Shtrihkadr.Recording';
  InstanceMutex = 'Local\Shtrihkadr.Instance';
  MinBuild = 19041;

var
  CheckPage: TWizardPage;
  ProblemText: TNewStaticText;
  FeaturesButton: TNewButton;
  Upgrade: Boolean;
  MediaProblem: Boolean;

function IsFirstInstall: Boolean;
begin
  Result := not Upgrade;
end;

{ Пустая строка — компьютер подходит. }
function FindProblem: String;
var
  Version: TWindowsVersion;
  Code: Integer;
  Details: AnsiString;
begin
  Result := '';
  MediaProblem := False;
  GetWindowsVersionEx(Version);
  if (Version.Major < 10) or (Version.Build < MinBuild) then begin
    Result := 'Нужна Windows 10 версии 2004 (сборка 19041) или новее. На этом компьютере сборка ' +
      IntToStr(Version.Build) + '.' + #13#10#13#10 +
      'Обновите Windows через «Параметры» → «Центр обновления» и нажмите «Проверить снова».';
    exit;
  end;
  if not IsX64OS then begin
    Result := 'Нужна 64-разрядная Windows для процессоров Intel и AMD (x64). Эта версия Windows не поддерживается.';
    exit;
  end;
  ExtractTemporaryFile('media_check.exe');
  if not Exec(ExpandConstant('{tmp}\media_check.exe'), ExpandConstant('"{tmp}\media_check.txt"'), '', SW_HIDE, ewWaitUntilTerminated, Code) then begin
    Result := 'Не удалось проверить мультимедийные компоненты Windows: ' + SysErrorMessage(Code) + #13#10#13#10 +
      'Разрешите запуск установщика в антивирусе и нажмите «Проверить снова».';
    exit;
  end;
  if not LoadStringFromFile(ExpandConstant('{tmp}\media_check.txt'), Details) then Details := '';
  Log(Format('media_check: %d (%s)', [Code, Trim(String(Details))]));
  if Code <> 0 then begin
    MediaProblem := True;
    Result := 'Для записи видео нужны мультимедийные компоненты Windows, а их нет. Так бывает в редакциях Windows N.' + #13#10#13#10 +
      '1. Нажмите «Открыть компоненты Windows» и выберите «Добавить компонент» или «Просмотреть компоненты».' + #13#10 +
      '2. Найдите «Пакет компонентов мультимедиа» (Media Feature Pack) и установите его. Понадобится интернет.' + #13#10 +
      '3. Перезагрузите компьютер и запустите установку ещё раз.' + #13#10#13#10 +
      'До этого файлы программы не копируются. Код проверки: ' + IntToStr(Code) + '.';
  end;
end;

function RecordingActive: Boolean;
begin
  Result := CheckForMutexes(RecordingMutex);
end;

{ Закрывает работающую программу её же командой. Во время записи программа команду не выполняет. }
function CloseRunning(const Exe: String): Boolean;
var
  Code, I: Integer;
begin
  Result := not CheckForMutexes(InstanceMutex);
  if Result then exit;
  if FileExists(Exe) then Exec(Exe, '--quit', '', SW_HIDE, ewNoWait, Code);
  for I := 1 to 150 do begin
    Sleep(100);
    if not CheckForMutexes(InstanceMutex) then begin
      Result := True;
      Sleep(300); { файлы освобождаются чуть позже признака }
      exit;
    end;
    if RecordingActive then exit;
  end;
end;

function FolderProblem(const Dir: String): String;
var
  Probe: String;
  Existed: Boolean;
begin
  Result := '';
  Existed := DirExists(Dir);
  Probe := AddBackslash(Dir) + 'write.tmp';
  if not ForceDirectories(Dir) or not SaveStringToFile(Probe, 'ok', False) then
    Result := 'Нет доступа к папке:' + #13#10 + Dir + #13#10#13#10 + 'Выберите другую папку, например в своём профиле.';
  DeleteFile(Probe);
  if not Existed then RemoveDir(Dir);
end;

procedure RefreshCheckPage;
var
  Problem: String;
begin
  Problem := FindProblem;
  if Problem = '' then
    ProblemText.Caption := 'Всё готово. Нажмите «Далее».'
  else
    ProblemText.Caption := Problem;
  FeaturesButton.Visible := MediaProblem;
  WizardForm.NextButton.Enabled := Problem = '';
end;

procedure RetryClick(Sender: TObject);
begin
  RefreshCheckPage;
end;

procedure FeaturesClick(Sender: TObject);
var
  Code: Integer;
begin
  ShellExec('open', 'ms-settings:optionalfeatures', '', '', SW_SHOWNORMAL, ewNoWait, Code);
end;

procedure InitializeWizard;
var
  RetryButton: TNewButton;
begin
  Upgrade := RegKeyExists(HKCU, 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{#AppKey}_is1');
  CheckPage := CreateCustomPage(wpWelcome, 'Проверка компьютера', 'Программе нужны компоненты Windows, которых пока нет.');
  ProblemText := TNewStaticText.Create(CheckPage);
  ProblemText.Parent := CheckPage.Surface;
  ProblemText.AutoSize := False;
  ProblemText.WordWrap := True;
  ProblemText.Width := CheckPage.SurfaceWidth;
  ProblemText.Height := CheckPage.SurfaceHeight - ScaleY(44);
  RetryButton := TNewButton.Create(CheckPage);
  RetryButton.Parent := CheckPage.Surface;
  RetryButton.Caption := 'Проверить снова';
  RetryButton.Top := CheckPage.SurfaceHeight - ScaleY(32);
  RetryButton.Width := ScaleX(130);
  RetryButton.Height := ScaleY(28);
  RetryButton.OnClick := @RetryClick;
  FeaturesButton := TNewButton.Create(CheckPage);
  FeaturesButton.Parent := CheckPage.Surface;
  FeaturesButton.Caption := 'Открыть компоненты Windows';
  FeaturesButton.Top := RetryButton.Top;
  FeaturesButton.Left := RetryButton.Width + ScaleX(8);
  FeaturesButton.Width := ScaleX(200);
  FeaturesButton.Height := RetryButton.Height;
  FeaturesButton.OnClick := @FeaturesClick;
end;

function ShouldSkipPage(PageID: Integer): Boolean;
begin
  Result := False;
  { Тихую установку страница остановила бы без объяснения: причину сообщает PrepareToInstall. }
  if PageID = CheckPage.ID then Result := WizardSilent or (FindProblem = '');
  { При обновлении остаются прежние настройки, спрашивать о них заново незачем. }
  if PageID = wpSelectTasks then Result := Upgrade;
end;

procedure CurPageChanged(CurPageID: Integer);
begin
  if CurPageID = CheckPage.ID then RefreshCheckPage;
end;

function NextButtonClick(CurPageID: Integer): Boolean;
var
  Problem: String;
begin
  Result := True;
  if CurPageID = wpSelectDir then begin
    Problem := FolderProblem(WizardDirValue);
    if Problem <> '' then begin
      SuppressibleMsgBox(Problem, mbError, MB_OK, IDOK);
      Result := False;
    end;
  end;
end;

{ Последний рубеж, в том числе для тихой установки: непустой ответ останавливает её до копирования файлов. }
function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := FindProblem;
  if Result <> '' then exit;
  Result := FolderProblem(ExpandConstant('{app}'));
  if Result <> '' then exit;
  while RecordingActive do
    if SuppressibleMsgBox('Идёт запись. Остановите её и дождитесь сохранения ролика, затем нажмите «Повторить».' + #13#10#13#10 +
      'Запись не прервётся.', mbInformation, MB_RETRYCANCEL, IDCANCEL) <> IDRETRY then begin
      Result := 'Идёт запись. Установку можно продолжить после сохранения ролика.';
      exit;
    end;
  if not CloseRunning(ExpandConstant('{app}\{#AppExe}')) then
    Result := '«{#AppName}» ещё работает. Закройте его через значок возле часов и запустите установку снова.';
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  Topmost: Cardinal;
begin
  { Программа прочитает выбор при первом запуске и удалит это значение. }
  if (CurStep = ssPostInstall) and IsFirstInstall then begin
    Topmost := 0;
    if WizardIsTaskSelected('topmost') then Topmost := 1;
    RegWriteDWordValue(HKCU, 'Software\Shtrihkadr', 'AlwaysOnTop', Topmost);
  end;
end;

function InitializeUninstall: Boolean;
begin
  Result := False;
  if RecordingActive then
    SuppressibleMsgBox('Идёт запись. Остановите её и дождитесь сохранения ролика, затем повторите удаление.', mbError, MB_OK, IDOK)
  else if not CloseRunning(ExpandConstant('{app}\{#AppExe}')) then
    SuppressibleMsgBox('«{#AppName}» ещё работает. Закройте его через значок возле часов и повторите удаление.', mbError, MB_OK, IDOK)
  else
    Result := True;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep <> usPostUninstall then exit;
  { Автозапуск мог быть включён уже в самой программе. }
  RegDeleteValue(HKCU, 'Software\Microsoft\Windows\CurrentVersion\Run', 'Shtrihkadr');
  RegDeleteValue(HKCU, 'Software\Microsoft\Windows\CurrentVersion\Explorer\StartupApproved\Run', 'Shtrihkadr');
  RegDeleteKeyIncludingSubkeys(HKCU, 'Software\Shtrihkadr');
  { Настройки, история и незавершённые записи остаются у пользователя, журнал диагностики больше не нужен. }
  DelTree(ExpandConstant('{localappdata}\Shtrihkadr\logs'), True, True, True);
end;
