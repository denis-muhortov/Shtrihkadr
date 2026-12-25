# Проверки по находкам итогового ревью спецификации: то, чего нет в A01–A20. Подключается из ui-acceptance.ps1.
. "$PSScriptRoot\session-lib.ps1"
Add-Type -TypeDefinition @'
using System; using System.Runtime.InteropServices;
public static class ReviewNative {
    [DllImport("user32.dll")] public static extern bool RegisterHotKey(IntPtr window, int id, uint mods, uint key);
    [DllImport("user32.dll")] public static extern bool UnregisterHotKey(IntPtr window, int id);
    [DllImport("user32.dll")] public static extern bool IsIconic(IntPtr window);
}
'@
$rvExe = Join-Path (Get-Location).Path 'build\bin\Release\Shtrihkadr\Shtrihkadr.exe'
function Rv-Json { Get-Content "$($script:Data)\settings.json" -Raw -Encoding UTF8 | ConvertFrom-Json }
function Rv-Tile([double]$x, [double]$y, [double]$w, [double]$h) { [pscustomobject]@{ X = $x; Y = $y; Width = $w; Height = $h } }

Section 'Рисунки возвращаются после блокировки' { Ses-Guard 'рисунки' {
    Ses-Start 'ink'; Pick-Scene; $clock = Ses-Record; Ses-At $clock 1; $r = Scene-Rect; $tile = Rv-Tile ($r.X + 240) ($r.Y + 150) 160 80
    $clean = Ses-Grab $tile; Press-Id 'Draw'; Press-Id 'InkArrow'; Drag ($r.X + 250) ($r.Y + 190) ($r.X + 385) ($r.Y + 190); Press-Id 'Draw'
    [void][Native]::SetCursorPos(5, 1000); Start-Sleep -Milliseconds 500; $drawn = Ses-Grab $tile; $stroke = Ses-Diff $clean $drawn
    Check 'Стрелка видна автору' ($stroke -ge 20) "изменённых точек $stroke"; Send-Lock $true; Start-Sleep -Milliseconds 500; $hidden = Ses-Grab $tile
    Check 'На время блокировки рисунок убран' ((Ses-Diff $clean $hidden) -le 5) "осталось точек $(Ses-Diff $clean $hidden)"; Send-Lock $false
    [void](Ses-Wait 'FrameCheckImage' 8); Press-Id 'AttentionAction'; Check 'Запись продолжена' ([bool](Ses-Wait 'Pause' 5)); Start-Sleep 1; Shot 'рисунки-после-блокировки'
    # Окно проверки кадра могло остаться поверх сцены: оно не относится к делу.
    Roots | Where-Object { $_.Current.Name -like '*Проверить кадр*' } | ForEach-Object { $_.GetCurrentPattern([System.Windows.Automation.WindowPattern]::Pattern).Close() }; Start-Sleep -Milliseconds 700
    $back = Ses-Grab $tile; Check 'После разблокировки рисунок снова виден автору' ((Ses-Diff $drawn $back) -le 5) "отличается точек $(Ses-Diff $drawn $back) из $stroke"
    Click-Button; Check 'Рисование само не включилось' (-not (Ses-Wait 'InkPen' 0)); foreach ($b in $clean, $drawn, $hidden, $back) { $b.Dispose() }; [void](Ses-Stop)
} }

Section 'Выход, когда ролик не собрался' { Ses-Guard 'выход' {
    try {
        $letter = Ses-Disk; $root = "${letter}:\sk"; New-Item -ItemType Directory -Force $root | Out-Null
        Ses-Start 'exit' @{ folders = @{ mode = 'shared'; shared = $root; cloudNoticeShown = $true } }; Pick-Scene; $clock = Ses-Record; Ses-At $clock 12
        Press-Id 'More'; Press-Id 'MoreExit'; $button = Ses-Wait 'CardAction-exit-0' 5; Check 'Карточка «Идёт запись» показана' ([bool]$button)
        Ses-Fill $letter 1MB; [void](Use-Element $button); $title = Card-Title 'error' 40; $text = Ses-Text 'CardText-error'; Shot 'выход-не-собрался'
        Check 'Программа не закрылась молча' (-not $script:App.HasExited -and $title -like '*Не удалось собрать ролик') $title
        Check 'Сказано, сколько сохранилось и где' ($text -like '*Фрагменты сохранены: 00:*' -and $text -like "*$root*") $text
        Check 'Есть «Повторить», папка и выход' ((@('Повторить', 'Выбрать другую папку', 'Открыть папку', 'Всё равно выйти') | Where-Object { -not (ByName $_ 1) }).Count -eq 0)
        Press-Name 'Всё равно выйти'; Check '«Всё равно выйти» закрывает программу' ($script:App.WaitForExit(15000))
        $kept = @(Get-ChildItem "$root\Незавершённые записи" -Recurse -Filter '*.mp4'); Check 'Фрагменты остались на диске' ($kept.Count -ge 2) "файлов $($kept.Count)"
    }
    catch { Shot 'выход-до-уборки'; Tree 'выход-до-уборки'; throw }
    finally { Ses-DiskOff }
} }

Section 'Занятое сочетание при запуске в трей' { Ses-Guard 'сочетание' {
    $taken = [ReviewNative]::RegisterHotKey([IntPtr]::Zero, 77, 3, 0x52)   # Ctrl+Alt+R
    try {
        Get-Process Shtrihkadr -ErrorAction SilentlyContinue | Stop-Process -Force; Start-Sleep -Milliseconds 300
        Start-App 'light' $true '--login' @{ general = @{ theme = 'light'; firstRunDone = $true; autostartAsked = $true; showPanelAtLogin = $false } } '-ses-tray'; Start-Sleep 4
        Check 'Программа стартовала без панели' ($taken -and -not $script:App.HasExited -and -not (Ses-Wait 'Record' 0))
        [void](Start-Process $rvExe -PassThru).WaitForExit(15000); Check 'Панель открылась' ([bool](Ses-Wait 'Record' 8)); $title = Card-Title 'hotkeys' 5
        Check 'При первом показе панели сказано о занятом сочетании' ($title -like '*Сочетание занято') "$title $(Ses-Text 'CardText-hotkeys')"; Shot 'сочетание-занято'
    } finally { [void][ReviewNative]::UnregisterHotKey([IntPtr]::Zero, 77) }
} }

Section 'Папка снимков в облаке, видео локально' { Ses-Guard 'облако' {
    $base = Join-Path $env:TEMP 'sk-review-cloud'; Remove-Item $base -Recurse -Force -ErrorAction SilentlyContinue; $videos = "$base\Видео"; $local = Join-Path $env:USERPROFILE 'Штрихкадр'
    $own = -not (Test-Path $local); New-Item -ItemType Directory -Force $videos, "$base\OneDrive\Снимки" | Out-Null
    try {
        Ses-Start 'cloud' @{ folders = @{ mode = 'separate'; videos = $videos; shots = "$base\OneDrive\Снимки"; videosConfirmed = $true } }
        Press-Id 'CameraModes'; Press-Id 'ShotMonitor'; $title = Card-Title 'folder-shot' 8; $text = Ses-Text 'CardText-folder-shot'; Shot 'облако-вопрос'
        Check 'О папке снимков спрошено, хотя папка видео уже выбрана' ($title -like '*Папку синхронизирует другая программа') $title
        Check 'Показаны оба адреса' ($text -like '*OneDrive*' -and $text -like "*снимки будут здесь: $local*") $text
        Press-Name 'Хранить на этом компьютере'; $file = WaitFor { Get-ChildItem $local -Filter *.png -ErrorAction SilentlyContinue | Select-Object -First 1 } 10
        Check 'Снимок лёг в локальную папку' ([bool]$file -and @(Get-ChildItem "$base\OneDrive" -Recurse -File).Count -eq 0) "$($file.FullName)"
        Start-Sleep 1; $folders = (Rv-Json).folders; Check 'Папка видео не изменилась' ($folders.videos -eq $videos -and $folders.shots -eq $local) "видео $($folders.videos); снимки $($folders.shots)"
    } finally { if ($own) { Remove-Item $local -Recurse -Force -ErrorAction SilentlyContinue }; Remove-Item $base -Recurse -Force -ErrorAction SilentlyContinue }
} }

Section 'Микрофон запрещён в Windows, проверка перед записью выключена' { Ses-Guard 'запрет' {
    $key = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\CapabilityAccessManager\ConsentStore\microphone\NonPackaged'
    $prior = (Get-ItemProperty $key -Name Value -ErrorAction SilentlyContinue).Value; if (-not (Test-Path $key)) { New-Item $key -Force | Out-Null }
    try {
        Ses-Start 'denied' @{ audio = (Ses-Audio $false $true); video = @{ countdown = 0; checkBeforeStart = $false } }; Pick-Scene
        Set-ItemProperty $key -Name Value -Value 'Deny'; $clock = Ses-Record; $title = Card-Title 'microphone' 6; Shot 'микрофон-запрещён'
        if ($title) {
            Check 'Названа причина и дан путь в параметры Windows' ($title -like '*Микрофон закрыт для программ' -and (ByName 'Разрешить в Windows' 1) -and (ByName 'Продолжить без микрофона' 1)) $title
            Press-Name 'Продолжить без микрофона'; Check 'Запись идёт без микрофона' ((Ses-Wait 'Pause' 2) -and (Ses-Text 'Microphone') -like '*Включить микрофон*') (Ses-Text 'Microphone')
        } elseif ((Ses-Text 'Microphone') -like 'Микрофон не отвечает*') {
            Check 'Названа причина и дан путь в параметры Windows' $false "канал отказал, а карточки о запрете нет; $(Card-Title 'speaker' 0)"
        } else { Unchecked 'Карточка о запрете микрофона' 'эта Windows не отказала программе в доступе' }
        [void](Ses-Stop)
    } finally { if ($prior) { Set-ItemProperty $key -Name Value -Value $prior } else { Remove-ItemProperty $key -Name Value -ErrorAction SilentlyContinue } }
} }

Section 'Планшетный режим: кнопки 44 × 44' { Ses-Guard 'планшет' {
    $env:SK_TOUCH = '1'
    try {
        Ses-Start 'touch'; Pick-Scene; $area = [System.Windows.Forms.Screen]::PrimaryScreen.WorkingArea
        foreach ($state in @(@{ n = 'готов'; ids = 'Source', 'Microphone', 'Speaker', 'Record', 'Camera', 'CameraModes', 'More', 'Collapse' }, @{ n = 'запись'; ids = 'Pause', 'Stop', 'Draw', 'Camera', 'More', 'Collapse' })) {
            if ($state.n -eq 'запись') { $clock = Ses-Record; Ses-At $clock 1 }
            $bad = foreach ($id in $state.ids) {
                $e = Ses-Wait $id 3; if (-not $e) { "$id нет"; continue }; $r = $e.Current.BoundingRectangle
                if ($r.Height -lt 44 -or $r.Width -lt 44 -or $r.Right -gt $area.Right -or $r.Left -lt $area.Left) { "$id $([int]$r.Width)×$([int]$r.Height)" }
            }
            Check "Планшет, $($state.n): кнопки не меньше 44 × 44 и на экране" (-not $bad) ($bad -join ', '); Shot "планшет-$($state.n)"
        }
        [void](Ses-Stop); Press-Id 'More'; Press-Id 'MoreSettings'; [void](Ses-Wait 'SettingsNavKeys' 10); Shot 'планшет-настройки'
    } finally { $env:SK_TOUCH = $null }
} }

Section 'Свёрнутое окно: снимок недоступен, «Развернуть окно» возвращает источник' { Ses-Guard 'свёрнуто' {
    Ses-Start 'restore'; $other = Start-Cover 'Окно для сворачивания'
    try {
        $window = Ses-Window $other 'Окно для сворачивания'; $handle = [IntPtr]$window.Current.NativeWindowHandle; Press-Id 'Source'; Press-Id 'SourceTabWindow'
        [void](Use-Element (WaitFor { Search-Like 'SourceWindow' '*Окно для сворачивания*' } 10)); Start-Sleep -Milliseconds 500; Keys '{ESC}'
        [Native]::Minimize($handle); Start-Sleep 1; Press-Id 'CameraModes'; $item = Ses-Wait 'ShotCurrent' 5; Shot 'свёрнуто-меню'
        Check 'Меню: текущий кадр отключён и названа причина' ($item -and -not $item.Current.IsEnabled -and $item.Current.Name -like '*окно свёрнуто*') $item.Current.Name
        Keys '{ESC}'; [Native]::Restore($handle); Start-Sleep 1; $clock = Ses-Record; Ses-At $clock 2; [Native]::Minimize($handle)
        [void](WaitFor { (Ses-Text 'Attention') -eq 'Окно свёрнуто' } 5); $action = Ses-Wait 'AttentionAction' 3; Shot 'свёрнуто-панель'
        Check 'Панель предлагает развернуть окно' ($action -and $action.Current.Name -like '*Развернуть окно*') $action.Current.Name
        [void](Use-Element $action); Check 'Окно развернулось' ([bool](WaitFor { -not [ReviewNative]::IsIconic($handle) } 5)); Check 'Показан кадр' ([bool](Ses-Wait 'FrameCheckImage' 8))
        Check 'Запись сама не продолжилась' (-not (Ses-Wait 'Pause' 0)) (Ses-Text 'Attention'); Press-Id 'AttentionAction'; Check 'Продолжение по команде' ([bool](Ses-Wait 'Pause' 5)); [void](Ses-Stop)
        # То же после ручной паузы: причина паузы другая, а окно всё равно можно вернуть.
        $clock = Ses-Record; Ses-At $clock 1; Press-Id 'Pause'; [void](Ses-Wait 'Resume' 5); [Native]::Minimize($handle)
        $told = WaitFor { (Ses-Text 'Attention') -eq 'Окно свёрнуто' } 5; $action = Ses-Wait 'AttentionAction' 3
        Check 'И на ручной паузе панель предлагает развернуть окно' ($told -and $action -and $action.Current.Name -like '*Развернуть окно*') (Ses-Text 'Attention')
        [Native]::Restore($handle); Start-Sleep 1; [void](Ses-Stop)
    } finally { if (-not $other.HasExited) { $other.Kill() } }
} }

Section 'Жёлтая рамка Windows вокруг источника' { Ses-Guard 'рамка' {
    $store = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\CapabilityAccessManager\ConsentStore\graphicsCaptureWithoutBorder'
    # Полоса поперёк левого края записываемого окна: слева чужой фон, справа белое поле сцены.
    function Rv-Frame { $r = Scene-Rect; $b = Ses-Grab (Rv-Tile ($r.X - 6) ($r.Y + 420) 14 120); $n = 0
        for ($y = 0; $y -lt $b.Height; $y++) { for ($x = 0; $x -lt $b.Width; $x++) { $p = $b.GetPixel($x, $y); if ($p.R -gt 180 -and $p.G -gt 150 -and $p.B -lt 110) { $n++ } } }; $b.Dispose(); $n }
    function Rv-Border([string]$rvState) {
        # Своя рамка программы легла бы поверх рамки Windows и спрятала её от замера.
        Ses-Start "border-$rvState" @{ general = @{ theme = 'light'; firstRunDone = $true; autostartAsked = $true; sourceFrame = $false } }; Pick-Scene; $clock = Ses-Record; Ses-At $clock 1.5; $n = Rv-Frame; Shot "рамка-$rvState"; [void](Ses-Stop)
        Press-Id 'More'; Press-Id 'MoreSettings'; [void](Ses-Wait 'SettingsNavRecording' 10); Press-Id 'SettingsNavRecording'; Start-Sleep 1; Shot "рамка-$rvState-настройки"; $n
    }
    try {
        $allowed = @(Rv-Border 'разрешено')[-1]; $silent = (Ses-Wait 'SettingsSizeEstimate' 3) -and -not (Ses-Wait 'SettingsBorderAllow' 1)
        foreach ($key in $store, "$store\NonPackaged") { Set-ItemProperty $key -Name Value -Value 'Deny' }
        $denied = @(Rv-Border 'запрещено')[-1]
        # Замер при запрете подтверждает, что рамка вообще видна этому способу проверки.
        if ($denied -eq 0) { Unchecked 'Рамка при разрешении и при запрете' 'после запрета Windows рамку не нарисовала' }
        else {
            Check 'При разрешении рамки на экране нет' ($allowed -eq 0) "жёлтых точек $allowed, при запрете $denied"
            Check 'При разрешении настройки о рамке молчат' $silent
            Check 'При запрете настройки объясняют рамку и ведут в параметры Windows' ([bool](Ses-Wait 'SettingsBorderAllow' 5))
        }
    } finally { foreach ($key in $store, "$store\NonPackaged") { Set-ItemProperty $key -Name Value -Value 'Allow' -ErrorAction SilentlyContinue } }
} }

Section 'Проверка уровня микрофона на паузе' { Ses-Guard 'проба' {
    Ses-Start 'probe' @{ audio = (Ses-Audio $false $true) }; Pick-Scene; Start-Tone 440; $clock = Ses-Record; Ses-At $clock 2; Press-Id 'Pause'; Start-Sleep -Milliseconds 500
    $meter = Ses-Meter 'Microphone'; Check 'На паузе пустой шкалы нет' ($meter -eq 0) "точек $meter"; Press-Id 'More'; Press-Id 'MoreSettings'; [void](Ses-Wait 'SettingsNavAudio' 10); Press-Id 'SettingsNavAudio'
    $button = Ses-Wait 'SettingsMicrophoneCheck' 8; Check 'Кнопка «Проверить» доступна на паузе' ($button -and $button.Current.IsEnabled); if ($button) { [void](Use-Element $button); Start-Sleep 1 }; Shot 'проба-на-паузе'
    Ses-Hot '^%p'; Check 'Запись продолжается после пробы' ([bool](Ses-Wait 'Pause' 5)); Start-Sleep 2; $clip = Probe (Ses-Stop).FullName '--tone', '440'
    Check 'Проба не испортила звук ролика' (Ses-Heard @(Ses-Levels $clip '440')) (Ses-Range @(Ses-Levels $clip '440'))
} }

Section 'Тяжёлый профиль: 60 кадров/с' { Ses-Guard 'профиль' {
    Ses-Start 'heavy' @{ video = @{ countdown = 0; fps = 60; size = 'source'; checkBeforeStart = $false } }; Press-Id 'Source'; Press-Id 'SourceTabScreen'
    [void](Use-Element (WaitFor { Search-Like 'SourceMonitor' '*' } 5)); Start-Sleep -Milliseconds 400; Keys '{ESC}'; [void](Use-Element (ById 'Record'))
    $title = WaitFor { if (Ses-Wait 'Stop' 0) { 'идёт запись' } else { Card-Title 'error' 0 } } 15; Shot 'профиль-60'
    if ($title -eq 'идёт запись') { Unchecked 'Предупреждение о тяжёлом профиле' 'эта машина успевает кодировать 60 кадров/с' }
    else {
        Check 'До записи сказано, что компьютер не успеет' ($title -like '*Компьютер может не успевать') "$title $(Ses-Text 'CardText-error')"
        Press-Name 'Записать 30 кадров/с'; Check 'Запись началась с 30 кадрами/с' ([bool](Ses-Wait 'Stop' 15)); Start-Sleep 1; Check 'Настройка изменилась' ((Rv-Json).video.fps -eq 30)
    }
    if (Ses-Wait 'Stop' 0) { Start-Sleep 1; [void](Ses-Stop) }
} }
