; Установщик «Штрихкадра» для текущего пользователя: без сети, прав администратора и перезагрузки.
; Сборка: scripts\build-installer.ps1 (передаёт AppVersion, SourceDir, CheckExe, RequiredMB и TempMB).
#ifndef AppVersion
  #error Запускайте scripts\build-installer.ps1
#endif
; Свободное место в МБ: на диске папки установки и на диске временной папки.
#ifndef RequiredMB
  #error Запускайте scripts\build-installer.ps1
#endif
#ifndef TempMB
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
; Только для локальной сверки состава. В списке могут быть пути сборочной машины.
OutputManifestFile=Shtrihkadr-Setup-{#AppVersion}-x64.manifest.txt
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
  CheckPage, SpacePage: TWizardPage;
  ProblemText, SpaceText: TNewStaticText;
  FeaturesButton: TNewButton;
  Upgrade: Boolean;
  MediaProblem: Boolean;
  Summary: String; { итог проверки компьютера одной строкой для шапки страницы }

function IsFirstInstall: Boolean;
begin
  Result := not Upgrade;
end;

{ Пустая строка — места хватает. Самой папки может ещё не быть: спрашиваем ближайшую существующую.
  Если диск не отвечает, причину назовёт проверка доступа к папке. }
function LowSpace(const Dir: String; NeedMB: Integer): String;
var
  Existing: String;
  Free, Total: Int64;
begin
  Result := '';
  Existing := Dir;
  while not DirExists(Existing) and (ExtractFileDir(Existing) <> Existing) do
    Existing := ExtractFileDir(Existing);
  if GetSpaceOnDisk64(Existing, Free, Total) and (Free div 1048576 < NeedMB) then
    Result := 'Мало места на диске ' + ExtractFileDrive(Dir) + '. Нужно ' + IntToStr(NeedMB) + ' МБ, свободно ' +
      IntToStr(Free div 1048576) + ' МБ.';
end;

function SpaceProblem(const Dir: String): String;
var
  NeedMB: Integer;
begin
  NeedMB := {#RequiredMB};
  { На одном диске с временной папкой место нужно под то и другое сразу. }
  if CompareText(ExtractFileDrive(Dir), ExtractFileDrive(ExpandConstant('{tmp}'))) = 0 then
    NeedMB := NeedMB + {#TempMB};
  Result := LowSpace(Dir, NeedMB);
  if Result = '' then exit;
  if Upgrade then
    Result := Result + #13#10#13#10 + 'Освободите место и нажмите «Проверить снова».'
  else
    Result := Result + #13#10#13#10 +
      'Освободите место или вернитесь назад и выберите папку на другом диске, затем нажмите «Проверить снова».';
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
  Summary := 'Компьютер подходит.';
  GetWindowsVersionEx(Version);
  if (Version.Major < 10) or (Version.Build < MinBuild) then begin
    Summary := 'Нужна более новая версия Windows.';
    Result := 'Нужна Windows 10 версии 2004 (сборка 19041) или новее. На этом компьютере сборка ' +
      IntToStr(Version.Build) + '.' + #13#10#13#10 +
      'Обновите Windows через «Параметры» → «Центр обновления» и нажмите «Проверить снова».';
    exit;
  end;
  if not IsX64OS then begin
    Summary := 'Эта версия Windows не подходит.';
    Result := 'Нужна 64-разрядная Windows для процессоров Intel и AMD (x64). Эта версия Windows не поддерживается.';
    exit;
  end;
  { До распаковки проверки: на полном диске она оборвалась бы ошибкой без объяснения. }
  Result := LowSpace(ExpandConstant('{tmp}'), {#TempMB});
  if Result <> '' then begin
    Summary := 'Мало места на диске.';
    Result := Result + ' Там временная папка установщика.' + #13#10#13#10 +
      'Освободите место и нажмите «Проверить снова».';
    exit;
  end;
  ExtractTemporaryFile('media_check.exe');
  if not Exec(ExpandConstant('{tmp}\media_check.exe'), ExpandConstant('"{tmp}\media_check.txt"'), '', SW_HIDE, ewWaitUntilTerminated, Code) then begin
    Summary := 'Не удалось проверить компьютер.';
    Result := 'Не удалось проверить мультимедийные компоненты Windows: ' + SysErrorMessage(Code) + #13#10#13#10 +
      'Разрешите запуск установщика в антивирусе и нажмите «Проверить снова».';
    exit;
  end;
  if not LoadStringFromFile(ExpandConstant('{tmp}\media_check.txt'), Details) then Details := '';
  Log(Format('media_check: %d (%s)', [Code, Trim(String(Details))]));
  if Code <> 0 then begin
    MediaProblem := True;
    Summary := 'Не хватает компонентов Windows.';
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

procedure ShowResult(Page: TWizardPage; Body: TNewStaticText; const Description, Problem: String);
begin
  Page.Description := Description;
  { Открытая страница шапку сама не перечитывает. }
  WizardForm.PageDescriptionLabel.Caption := Description;
  if Problem = '' then
    Body.Caption := 'Всё готово. Нажмите «Далее».'
  else
    Body.Caption := Problem;
  WizardForm.NextButton.Enabled := Problem = '';
end;

procedure RefreshPage(PageID: Integer);
var
  Problem: String;
begin
  if PageID = CheckPage.ID then begin
    Problem := FindProblem;
    ShowResult(CheckPage, ProblemText, Summary, Problem);
    FeaturesButton.Visible := MediaProblem;
  end else if PageID = SpacePage.ID then begin
    Problem := SpaceProblem(WizardDirValue);
    if Problem = '' then
      ShowResult(SpacePage, SpaceText, 'Места достаточно.', Problem)
    else
      ShowResult(SpacePage, SpaceText, 'Для установки не хватает места.', Problem);
  end;
end;

procedure RetryClick(Sender: TObject);
begin
  RefreshPage(WizardForm.CurPageID);
end;

procedure FeaturesClick(Sender: TObject);
var
  Code: Integer;
begin
  ShellExec('open', 'ms-settings:optionalfeatures', '', '', SW_SHOWNORMAL, ewNoWait, Code);
end;

{ Текст причины и под ним «Проверить снова». }
function CreateRetryButton(Page: TWizardPage; var Body: TNewStaticText): TNewButton;
begin
  Body := TNewStaticText.Create(Page);
  Body.Parent := Page.Surface;
  Body.AutoSize := False;
  Body.WordWrap := True;
  Body.Width := Page.SurfaceWidth;
  Body.Height := Page.SurfaceHeight - ScaleY(44);
  Result := TNewButton.Create(Page);
  Result.Parent := Page.Surface;
  Result.Caption := 'Проверить снова';
  Result.Top := Page.SurfaceHeight - ScaleY(32);
  Result.Width := ScaleX(130);
  Result.Height := ScaleY(28);
  Result.OnClick := @RetryClick;
end;

procedure InitializeWizard;
var
  RetryButton: TNewButton;
begin
  Upgrade := RegKeyExists(HKCU, 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{#AppKey}_is1');
  CheckPage := CreateCustomPage(wpWelcome, 'Проверка компьютера', '');
  RetryButton := CreateRetryButton(CheckPage, ProblemText);
  { Место под программу проверяется после выбора папки: можно вернуться и взять другой диск. При обновлении
    страница папки пропускается, а эта остаётся. На самой странице папки предупреждает сам Inno Setup. }
  SpacePage := CreateCustomPage(wpSelectDir, 'Место на диске', '');
  CreateRetryButton(SpacePage, SpaceText);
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
  if PageID = SpacePage.ID then Result := WizardSilent or (SpaceProblem(WizardDirValue) = '');
  { При обновлении остаются прежние настройки, спрашивать о них заново незачем. }
  if PageID = wpSelectTasks then Result := Upgrade;
end;

procedure CurPageChanged(CurPageID: Integer);
begin
  RefreshPage(CurPageID);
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
  Result := SpaceProblem(ExpandConstant('{app}'));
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
