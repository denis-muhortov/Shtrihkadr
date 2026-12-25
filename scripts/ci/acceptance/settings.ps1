# Приёмка A01, A02, A08: запуск и ярлык, скрытие и возврат панели, палитра; отсчёт, язычок, рамка, история, редактор,
# первый запуск, диагностика.
# Подключается из ui-acceptance.ps1. Пиксели экрана читаются, поэтому окна программы видны в захвате.
. "$PSScriptRoot\settings-lib.ps1"
$stYellow = 0xFFDF88  # цвет пера по умолчанию

Section 'A01 · Запуск при входе и автозапуск' {
    $run = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run'; $prior = (Get-ItemProperty $run -ErrorAction SilentlyContinue).Shtrihkadr
    $store = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\CapabilityAccessManager\ConsentStore\microphone\NonPackaged\' + $stExe.Replace('\', '#')
    function St-Mic { [string](Get-ItemProperty $store -ErrorAction SilentlyContinue).LastUsedTimeStart }
    Unchecked 'A01: вход в Windows' 'настоящего входа нет, --login запускает сам сценарий'; $done = $false
    try {
        $before = St-Mic; $r = Scene-Rect; St-Mouse ($r.X + 900) ($r.Y + 600); $sceneHandle = [IntPtr]$sceneWindow.Current.NativeWindowHandle
        Check 'До запуска фокус у окна сцены' ([Native]::GetForegroundWindow() -eq $sceneHandle)
        St-Start 'a01' @{ audio = @{ rememberMicrophone = $true; microphone = $true } } '--login'; Start-Sleep 2
        Check 'Фокус после --login остался у окна сцены' ([Native]::GetForegroundWindow() -eq $sceneHandle); $panels = @(St-Root 'Record')
        Check 'Панель появилась один раз' ($panels.Count -eq 1) "окон с кнопкой записи: $($panels.Count)"
        $style = [SkAcceptSettings]::GetWindowLong([IntPtr]$panels[0].Current.NativeWindowHandle, -20)
        Check 'Панель поверх обычных окон (WS_EX_TOPMOST)' (($style -band 8) -ne 0) ('exstyle {0:X}' -f $style)
        Check 'Запись не идёт, файлов нет' ((-not (ById 'Stop' 0.5)) -and (Videos).Count -eq 0 -and (Pictures).Count -eq 0); $atLogin = St-Mic; Shot 'A01-вход'
        Press-Id 'More'; Press-Id 'MoreHide'; Check 'Панель скрыта' ([bool](WaitFor { -not (ById 'Record' 0.2) } 5)); $second = Start-Process $stExe -PassThru
        Check 'Второй запуск завершается сам' ($second.WaitForExit(15000)); $count = @(Get-Process Shtrihkadr -ErrorAction SilentlyContinue).Count
        Check 'Второй процесс не остаётся' ($count -eq 1) "процессов: $count"; Check 'Второй запуск возвращает панель' ([bool](ById 'Record' 8))

        Press-Id 'More'; Press-Id 'MoreHide'; [void](WaitFor { -not (ById 'Record' 0.2) } 5)
        $lnk = "$env:APPDATA\Microsoft\Windows\Start Menu\Programs\Штрихкадр.lnk"
        # WScript.Shell не читает путь вне ANSI-страницы машины: ярлык читается из копии с латинским именем.
        $copy = Join-Path $env:TEMP 'sk-a01.lnk'; Copy-Item -LiteralPath $lnk -Destination $copy -Force
        Check 'Ярлык ведёт на эту программу' ((New-Object -ComObject WScript.Shell).CreateShortcut($copy).TargetPath -eq $stExe); Remove-Item $copy -Force
        Start-Process $lnk; Check 'Ярлык возвращает ту же панель' ([bool](ById 'Record' 8)); Start-Sleep 3
        Check 'После ярлыка процесс один' (@(Get-Process Shtrihkadr -ErrorAction SilentlyContinue).Count -eq 1)

        St-Settings 'SettingsNavGeneral'; $toggle = ById 'SettingsAutostart' 8
        Check 'Переключатель автозапуска доступен' ([bool](WaitFor { $toggle.Current.IsEnabled } 8))
        $flip = $toggle.GetCurrentPattern([System.Windows.Automation.TogglePattern]::Pattern)
        if ("$($flip.Current.ToggleState)" -eq 'On') { $flip.Toggle(); Start-Sleep 1 }; $flip.Toggle()
        $value = WaitFor { (Get-ItemProperty $run -ErrorAction SilentlyContinue).Shtrihkadr } 8
        Check 'Включение пишет Run с --login' ($value -eq "`"$stExe`" --login") "$value"; Shot 'A01-автозапуск'; [void](WaitFor { $toggle.Current.IsEnabled } 8)
        $flip.Toggle(); Check 'Выключение убирает значение Run' ([bool](WaitFor { -not (Get-ItemProperty $run -ErrorAction SilentlyContinue).Shtrihkadr } 8))
        St-Close '*Настройки*'
        # Проверка самого способа: при записи с микрофоном реестр обязан отметить доступ.
        Pick-Scene; [void](St-Record $script:Files); $recorded = WaitFor { $now = St-Mic; if ($now -and $now -ne $atLogin) { $now } } 8
        Check 'Реестр отмечает микрофон во время записи' ([bool]$recorded) 'без этого следующая проверка пуста'
        Check 'При --login микрофон не открывался' ([bool]$recorded -and $atLogin -eq $before) "до «$before», после входа «$atLogin»"; Stop-App; $done = $true
    } finally {
        St-Clean $done 'A01'
        if ($prior) { Set-ItemProperty $run -Name Shtrihkadr -Value $prior }
        else { Remove-ItemProperty $run -Name Shtrihkadr -ErrorAction SilentlyContinue }
    }
}

# Значок в области уведомлений: на панели задач или в окне переполнения. Ничего, если UI Automation его не видит.
function St-TrayIcon {
    $find = { param($root) foreach ($e in $root.FindAll($Descendants, [System.Windows.Automation.Condition]::TrueCondition)) { if ($e.Current.Name -like 'Штрихкадр · *') { return $e } } }
    $top = [System.Windows.Automation.TreeScope]::Children
    $bar = $UIA::RootElement.FindFirst($top, (St-Condition $UIA::ClassNameProperty 'Shell_TrayWnd')); if (-not $bar) { return }
    $icon = & $find $bar; if ($icon) { return $icon }
    $more = $bar.FindFirst($Descendants, (St-Condition $UIA::NameProperty 'Show Hidden Icons')); if (-not $more) { return }
    St-Click $more; Start-Sleep 1
    $fly = $UIA::RootElement.FindFirst($top, (St-Condition $UIA::ClassNameProperty 'TopLevelWindowForOverflowXamlIsland')); if ($fly) { & $find $fly }
}
Section 'A02 · Скрыть и вернуть: трей и клавиши' {
    Unchecked 'A02: второй монитор и его отключение' 'монитор один'; $done = $false
    try {
        St-Start 'a02'; Pick-Scene; Press-Id 'Record'; Check 'A02: запись началась' ([bool](ById 'Stop' 10))
        Press-Id 'More'; Press-Id 'MoreHide'; Check 'Панель скрыта во время записи' ([bool](WaitFor { -not (ById 'Stop' 0.2) } 5))
        $icon = St-TrayIcon
        if ($icon) {
            St-Click $icon; Check 'Щелчок по значку в трее возвращает панель' ([bool](ById 'Stop' 5)); $lost = St-Offscreen 'Pause', 'Stop'
            Check 'После трея управление записью на экране' (-not $lost) $lost
        } else { Unchecked 'A02: возврат через трей' 'значок не найден в UI Automation'; Keys '{ESC}' }
        if (-not (ById 'Stop' 0.5)) { Keys '^% '; [void](ById 'Stop' 5) }
        Press-Id 'More'; Press-Id 'MoreHide'; Check 'Панель снова скрыта' ([bool](WaitFor { -not (ById 'Stop' 0.2) } 5)); Keys '^% '
        Check 'Ctrl+Alt+Space возвращает панель при записи' ([bool](ById 'Stop' 5)); $lost = St-Offscreen 'Pause', 'Stop'
        Check 'После клавиш управление записью на экране' (-not $lost) $lost
        Check 'Запись не прервалась и сохраняется' ([bool](St-Stop $script:Files)); Stop-App; $done = $true
    } finally { St-Clean $done 'A02' }
}

Section 'A08 · Палитра и рисование' {
    St-Start 'a08'; Pick-Scene
    # Участки в свободной белой части сцены: x, y от угла окна, ширина, высота.
    $areas = @{ pen = 330, 470, 150, 80; marker = 510, 485, 140, 50; top = 700, 462, 80, 16; bottom = 700, 612, 80, 16; text = 852, 470, 150, 60 }
    $r = Scene-Rect; $clean = @{}
    foreach ($k in $areas.Keys) { $a = $areas[$k]; $clean[$k] = [SkAcceptSettings]::Screen($r.X + $a[0], $r.Y + $a[1], $a[2], $a[3]) }
    function St-Ink([string]$k) {
        $a = $areas[$k]; [SkAcceptSettings]::Differ($clean[$k], [SkAcceptSettings]::Screen($r.X + $a[0], $r.Y + $a[1], $a[2], $a[3]), 24)
    }
    function St-Seen([string]$name, [string]$k, [bool]$drawn) {
        $ok = WaitFor { $n = St-Ink $k; if (($drawn -and $n -gt 30) -or (-not $drawn -and $n -le 5)) { $true } } 4
        Check $name ([bool]$ok) "отличающихся пикселей: $(St-Ink $k)"
    }
    function St-Line($x1, $y1, $x2, $y2) { Drag ($r.X + $x1) ($r.Y + $y1) ($r.X + $x2) ($r.Y + $y2) }
    Keys '^%d'; Check 'Ctrl+Alt+D включает рисование до записи' ([bool](ById 'InkPen' 8))  # пера на панели в «Готово» нет
    Start-Sleep -Milliseconds 2200  # подсказка «Esc для возврата» гаснет сама
    Press-Id 'InkPen'; St-Line 340 480 470 540; St-Seen 'Перо рисует' 'pen' $true
    Press-Id 'InkMarker'; St-Line 520 510 640 510; St-Seen 'Маркер рисует' 'marker' $true
    Press-Id 'InkRectangle'; St-Line 680 470 800 540; St-Seen 'Прямоугольник рисуется' 'top' $true; Press-Id 'InkText'
    St-Mouse ($r.X + 860) ($r.Y + 485); Keys 'ABC123'; Keys '^{ENTER}'
    St-Seen 'Текст появляется' 'text' $true; Shot 'A08-разметка'; Press-Id 'InkEraser'; St-Line 330 510 480 510; St-Seen 'Ластик стирает перо' 'pen' $false
    St-Seen 'Ластик не тронул маркер' 'marker' $true; Press-Id 'InkSelect'; St-Line 680 505 680 585
    St-Seen 'Перенос убрал фигуру с прежнего места' 'top' $false; St-Seen 'Перенос поставил фигуру на новое' 'bottom' $true; Shot 'A08-перенос'
    Press-Id 'InkUndo'; St-Seen 'Отмена возвращает на место' 'top' $true; St-Seen 'Отмена убирает с нового' 'bottom' $false
    Press-Id 'InkRedo'; St-Seen 'Повтор переносит снова' 'bottom' $true; Press-Id 'InkClear'
    foreach ($k in 'marker', 'bottom', 'text') { St-Seen "Очистка убирает участок $k" $k $false }

    $button = (Scene-Element 'Кнопка сцены').Current.BoundingRectangle
    Press-Id 'InkPen'; Drag ($button.X - 10) ($button.Y + $button.Height / 2) ($button.Right + 60) ($button.Y + $button.Height / 2); $clicks = SceneClicks
    Click-Button; Check 'При рисовании щелчок не доходит до программы' ((SceneClicks) -eq $clicks) (SceneTitle); Keys '{ESC}'
    Check 'Esc закрывает палитру' ([bool](WaitFor { -not (ById 'InkPen' 0.2) } 5)); Click-Button
    Check 'После Esc щелчок сквозь рисунок прошёл один раз' ((SceneClicks) -eq $clicks + 1) (SceneTitle); Shot 'A08-после-esc'; $video = St-Record $script:Files
    Check 'Ролик с разметкой записан' ([bool]$video); $frame = "$($out.FullName)\a08-frame.png"; Remove-Item $frame -ErrorAction SilentlyContinue
    if ($video) { [void](Probe $video.FullName '--frame', "0.8,$frame") }; $yellow = 0
    if (Test-Path $frame) {
        $bitmap = New-Object System.Drawing.Bitmap $frame
        $yellow = [SkAcceptSettings]::Like([SkAcceptSettings]::Part($bitmap, 0, 450, $bitmap.Width, $bitmap.Height - 450), $stYellow, 45); $bitmap.Dispose()
    }
    Check 'Разметка попала в ролик' ($yellow -gt 150) "жёлтых пикселей в нижней части кадра: $yellow"; Stop-App
}

Section 'Отсчёт: начать сразу, отменить, заново' {
    St-Start 'count' @{ video = @{ countdown = 5 } }; Pick-Scene; Press-Id 'Record'
    Check 'Идёт отсчёт' ([bool](ById 'CountdownCancel' 8) -and -not (ById 'Stop' 0.2)); Shot 'Отсчёт'; Press-Id 'CountdownCancel'
    Check 'Отмена возвращает готовность' ([bool](ById 'Record' 5)); Start-Sleep -Milliseconds 5500
    Check 'После отмены запись не началась' ((-not (ById 'Stop' 0.2)) -and (Videos).Count -eq 0); Press-Id 'Record'; [void](ById 'CountdownSkip' 8)
    $clock = [Diagnostics.Stopwatch]::StartNew(); Press-Id 'CountdownSkip'; $ok = ById 'Stop' 8
    Check '«Начать сразу» не ждёт конца отсчёта' ($ok -and $clock.Elapsed.TotalSeconds -lt 3) ('{0:n1} с' -f $clock.Elapsed.TotalSeconds); Start-Sleep 1
    Check 'Запись после пропуска сохраняется' ([bool](St-Stop $script:Files)); Press-Id 'Record'; [void](ById 'CountdownRestart' 8); Start-Sleep -Milliseconds 2500
    $clock.Restart(); Press-Id 'CountdownRestart'; $ok = ById 'Stop' 12
    Check '«Начать заново» считает сначала' ($ok -and $clock.Elapsed.TotalSeconds -gt 4.2) ('{0:n1} с' -f $clock.Elapsed.TotalSeconds); Start-Sleep 1
    [void](St-Stop $script:Files); Stop-App
}

Section 'Свёрнутая панель: язычок у края' {
    function St-Window([string]$id) { @(St-Root $id)[0] }
    St-Start 'compact'; Start-Sleep -Milliseconds 600; $window = St-Window 'Grip'; $full = $window.Current.BoundingRectangle
    $k = [SkAcceptSettings]::GetDpiForWindow([IntPtr]$window.Current.NativeWindowHandle) / 96.0
    Press-Id 'Collapse'; $expand = ById 'Expand' 5; Start-Sleep -Milliseconds 600  # панель сворачивается плавно
    Check 'Панель свёрнута в язычок' ($expand -and -not (ById 'Record' 0.2) -and -not (ById 'Camera' 0.2))
    if (-not $expand) { throw 'Нет язычка' }
    $tab = $expand.Current.BoundingRectangle; $work = [System.Windows.Forms.Screen]::PrimaryScreen.WorkingArea
    Check 'Язычок узкий' ($tab.Width -le 80 * $k) ('{0:n0} точек, предел {1:n0}' -f $tab.Width, (80 * $k))
    Check 'Язычок прижат к верхнему краю рабочей области' ([Math]::Abs($tab.Top - $work.Top) -le 2 * $k) "верх $($tab.Top), край $($work.Top)"
    Shot 'Язычок'; St-Click $expand  # настоящий щелчок: панель становится активной
    Check 'Панель развёрнута обратно' ([bool](ById 'Microphone' 5) -and -not (ById 'Expand' 0.2)); Start-Sleep -Milliseconds 600
    $again = (St-Window 'Grip').Current.BoundingRectangle
    $moved = @(($again.X - $full.X), ($again.Y - $full.Y), ($again.Width - $full.Width), ($again.Height - $full.Height) | ForEach-Object { [Math]::Abs($_) })
    Check 'Панель вернулась на прежнее место' (($moved | Measure-Object -Maximum).Maximum -le 2) "$full -> $again"
    if ([Native]::GetForegroundWindow() -eq [IntPtr](St-Window 'Grip').Current.NativeWindowHandle) {
        Keys '%{F4}'; Check 'Alt+F4 сворачивает панель, а не закрывает программу' ([bool](ById 'Expand' 5) -and -not $script:App.HasExited); Press-Id 'Expand'
    } else { Unchecked 'Alt+F4 на панели' 'панель не стала активной' }
    Pick-Scene; Press-Id 'Record'; [void](ById 'Stop' 10); Press-Id 'Collapse'; $timer = ById 'TabTimer' 5
    Check 'При записи язычок показывает время вместо кнопок' ($timer -and $timer.Current.Name -match '\d' -and -not (ById 'Stop' 0.2)) "$(if ($timer) { $timer.Current.Name })"
    Shot 'Язычок-запись'; Press-Id 'Expand'; Check 'Развёрнутая при записи панель даёт остановить' ([bool](ById 'Stop' 5))
    Check 'Запись со свёрнутой панелью сохраняется' ([bool](St-Stop $script:Files)); Stop-App
    # В 1.1.0 язычок откреплённой панели после второго сворачивания оставался под чужим окном.
    St-Start 'unpinned' @{ general = @{ theme = 'light'; firstRunDone = $true; autostartAsked = $true; alwaysOnTop = $false } }; $styles = @()
    foreach ($id in 'Collapse', 'Expand', 'Collapse', 'Expand', 'Collapse') {
        Press-Id $id; $next = $(if ($id -eq 'Collapse') { 'Expand' } else { 'Collapse' }); [void](ById $next 5); Start-Sleep -Milliseconds 400
        $styles += ([SkAcceptSettings]::GetWindowLong([IntPtr](St-Window $next).Current.NativeWindowHandle, -20) -band 8) -ne 0
    }
    Check 'Откреплённая панель: поверх окон только язычок' (($styles -join ' ') -eq 'True False True False True') ($styles -join ' '); Stop-App
}

Section 'Рамка вокруг источника и отметки меню' {
    St-Start 'frame'; Check 'Без источника рамки нет' ((Frame-Strips)[0] -eq 0)
    Pick-Scene; Check 'У выбранного источника есть рамка' ([bool](WaitFor { (Frame-Strips)[0] -eq 4 } 5)) "полос: $((Frame-Strips)[0])"
    $window = Scene-Rect; $f = Frame-Strips; $k = [SkAcceptSettings]::GetDpiForWindow([IntPtr]$sceneWindow.Current.NativeWindowHandle) / 96.0
    # Границы окна у UI Automation и видимые (DWM) расходятся на несколько точек.
    $gaps = @(($f[1] - $window.Left), ($f[2] - $window.Top), ($f[3] - $window.Right), ($f[4] - $window.Bottom) | ForEach-Object { [Math]::Abs($_) })
    Check 'Рамка стоит вокруг окна сцены' (($gaps | Measure-Object -Maximum).Maximum -le 16 * $k) "отступы: $($gaps -join ', ')"
    Shot 'Рамка'; Press-Id 'More'; Press-Id 'MoreFrame'
    Check 'Пункт «Рамка вокруг записи» убирает рамку' ([bool](WaitFor { (Frame-Strips)[0] -eq 0 } 5)) "полос: $((Frame-Strips)[0])"
    Check 'Меню после отметки осталось открытым' ([bool](ById 'MoreFrame' 1))
    Check 'Выключенная рамка записана в настройки' ([bool](WaitFor { (St-Json).general.sourceFrame -eq $false } 5))
    Press-Id 'MoreFrame'
    Check 'Вторая отметка подряд возвращает рамку' ([bool](WaitFor { (Frame-Strips)[0] -eq 4 } 5)) "полос: $((Frame-Strips)[0])"
    Check 'Меню после двух отметок всё ещё открыто' ([bool](ById 'MoreSettings' 1))
    Keys '{ESC}'; Check 'Esc закрывает меню одним нажатием' ([bool](WaitFor { -not (ById 'MoreSettings' 0.2) } 5)); Stop-App
}

Section 'Повторное нажатие и щелчок мышью при раскрытом' {
    St-Start 'clicks'; Start-Sleep -Milliseconds 600
    foreach ($pair in @('Source', 'SourceTabWindow'), @('More', 'MoreSettings')) {
        $button, $inside = $pair
        St-Click (ById $button); Check "Щелчок по $button раскрывает" ([bool](ById $inside 5))
        St-Click (ById $button); Start-Sleep -Milliseconds 700
        Check "Повторный щелчок по $button закрывает" (-not (ById $inside 0.5))
    }
    function St-Sound { (ById 'Speaker').Current.Name }
    if (-not (ById 'Speaker').Current.IsEnabled) { Unchecked 'Щелчок по кнопке мимо подсказки и меню' 'звук компьютера недоступен' }
    else {
        [Native]::Hover(5, 900); Start-Sleep -Milliseconds 500  # новая подсказка — только после ухода указателя
        $b = (ById 'More').Current.BoundingRectangle; [Native]::Hover($b.X + 14, $b.Y + 14)
        Check 'Показана подсказка соседней кнопки' ([bool](WaitFor { Tip-Window } 4)); $was = St-Sound; St-Click (ById 'Speaker')
        Check 'Щелчок при видимой подсказке срабатывает с первого раза' ([bool](WaitFor { (St-Sound) -ne $was } 4)) "$was -> $(St-Sound)"
        St-Click (ById 'More'); Check 'Меню открыто перед щелчком по панели' ([bool](ById 'MoreSettings' 5)); $was = St-Sound; St-Click (ById 'Speaker')
        Check 'Щелчок при открытом меню срабатывает с первого раза' ([bool](WaitFor { (St-Sound) -ne $was } 4)) "$was -> $(St-Sound)"
        Check 'Этот же щелчок закрыл меню' ([bool](WaitFor { -not (ById 'MoreSettings' 0.2) } 5))
    }
    Stop-App
}

Section 'История и копирование файла' {
    St-Start 'history'; Pick-Scene; [System.Windows.Forms.Clipboard]::Clear(); $video = St-Record $script:Files
    if (-not $video) { throw 'Нет ролика для истории' }; Press-Id 'CardAction-saved-1'; $path = $video.FullName
    # Папка временных файлов на CI записана коротким именем: сравнивается сам файл, а не строка пути.
    $copied = { foreach ($f in [System.Windows.Forms.Clipboard]::GetFileDropList()) { if ((Test-Path $f) -and (Get-Item $f).FullName -eq (Get-Item $path).FullName) { return $true } } }
    $held = { "в буфере: $(@([System.Windows.Forms.Clipboard]::GetFileDropList()) -join ', '); ждали: $path" }
    Check '«Скопировать файл» на карточке кладёт файл в буфер' ([bool](WaitFor $copied 5)) (& $held); [System.Windows.Forms.Clipboard]::Clear()
    Press-Id 'More'; Press-Id 'MoreHistory'; $copy = WaitFor { Search-Like 'HistoryCopy' "*$($video.Name)*" } 8; Check 'Ролик есть в истории' ([bool]$copy)
    [void](Use-Element $copy); Check 'Копирование из истории кладёт файл в буфер' ([bool](WaitFor $copied 5)) (& $held)
    [void](Use-Element (Search-Like 'HistoryMore' "*$($video.Name)*")); Start-Sleep -Milliseconds 400; Press-Id 'HistoryRename'
    (ById 'HistoryRenameInput').GetCurrentPattern([System.Windows.Automation.ValuePattern]::Pattern).SetValue('renamed-clip'); Press-Id 'HistoryRenameSave'
    $renamed = Join-Path $script:Files 'renamed-clip.mp4'
    Check 'Переименование меняет имя файла' ([bool](WaitFor { (Test-Path $renamed) -and -not (Test-Path $path) } 5))
    $row = WaitFor { Search-Like 'HistoryMore' '*renamed-clip.mp4*' } 5; Check 'Запись списка получила новое имя' ([bool]$row); Shot 'История'
    $store = "$($script:Data)\history.json"
    Check 'history.json знает новое имя' ([bool](WaitFor { (Test-Path $store) -and (Select-String $store -Pattern 'renamed-clip' -Quiet) } 5))
    [void](Use-Element $row); Start-Sleep -Milliseconds 400; Press-Id 'HistoryRemove'
    Check '«Убрать из списка» убирает запись' ([bool](WaitFor { -not (Search-Like 'HistoryMore' '*renamed-clip.mp4*') } 5))
    Check 'Файл после удаления из списка остался' (Test-Path $renamed)
    Check 'history.json без убранной записи' ([bool](WaitFor { (Test-Path $store) -and -not (Select-String $store -Pattern 'renamed-clip' -Quiet) } 5))
    St-Close '*Последние файлы*'; Stop-App
}

Section 'Редактор снимка' {
    St-Start 'editor'; Pick-Scene; Press-Id 'CameraModes'; Press-Id 'ShotCurrent'; $original = St-New $script:Files '*.png' @()
    if (-not $original) { throw 'Исходный снимок не сохранён' }; $hash = (Get-FileHash $original.FullName).Hash; Press-Id 'CardAction-shot-1'
    if (-not (ById 'ShotCanvas' 10)) { throw 'Редактор не открылся' }; $source = New-Object System.Drawing.Bitmap $original.FullName
    St-Names 'редактор снимка'
    # Клиентские координаты сцены 1200x640 в точки снимка.
    $bx = [int](($source.Width - 1200) / 2); $by = $source.Height - 640 - $bx
    function St-Edit([string]$tool, $x1, $y1, $x2, $y2) {
        Press-Id $tool; $c = (ById 'ShotCanvas').Current.BoundingRectangle
        $k = [Math]::Min(1.0, [Math]::Min(($c.Width - 24) / $source.Width, ($c.Height - 24) / $source.Height))
        $x = $c.X + ($c.Width - $source.Width * $k) / 2; $y = $c.Y + ($c.Height - $source.Height * $k) / 2
        Drag ($x + ($bx + $x1) * $k) ($y + ($by + $y1) * $k) ($x + ($bx + $x2) * $k) ($y + ($by + $y2) * $k)
    }
    St-Edit 'ShotRectangle' 400 450 700 600; St-Edit 'ShotBlur' 40 325 580 395; St-Edit 'ShotCrop' 20 20 820 620; Press-Id 'ShotCropApply'
    Start-Sleep -Milliseconds 700; Shot 'Редактор'; $reviewed = ById 'ShotReviewed' 0.5
    if ($reviewed) { [void](Use-Element $reviewed); Start-Sleep -Milliseconds 300 }; [System.Windows.Forms.Clipboard]::Clear(); Press-Id 'ShotCopy'
    $clip = WaitFor { [System.Windows.Forms.Clipboard]::GetImage() } 10; $known = @(Pictures | ForEach-Object FullName); Press-Id 'ShotSave'
    $saved = St-New $script:Files '*.png' $known; Check 'Изменённая копия сохранена новым файлом' ([bool]$saved)
    Check 'Исходный снимок не изменён' ((Get-FileHash $original.FullName).Hash -eq $hash)
    Check 'Редактор после сохранения открыт и подтверждает его' ([bool](WaitFor { (ById 'ShotStatus' 0.5).Current.Name -like 'Снимок сохранён*' } 5) -and [bool](ById 'ShotCanvas' 1)) (ById 'ShotStatus' 0.5).Current.Name
    Check 'Сохранённый снимок закрывается без вопроса' (Close-Shot)
    if ($saved) {
        $edit = New-Object System.Drawing.Bitmap $saved.FullName
        Check 'Обрезка дала 800x600' ([Math]::Abs($edit.Width - 800) -le 6 -and [Math]::Abs($edit.Height - 600) -le 6) "$($edit.Width)x$($edit.Height)"
        $line = [SkAcceptSettings]::Like([SkAcceptSettings]::Part($edit, 370, 505, 20, 1), $stYellow, 40)
        Check 'Нарисованный прямоугольник в файле' ($line -gt 0) "жёлтых точек на кромке: $line"
        $was = [SkAcceptSettings]::Dark([SkAcceptSettings]::Part($source, $bx + 60, $by + 335, 480, 55))
        $is = [SkAcceptSettings]::Dark([SkAcceptSettings]::Part($edit, 40, 315, 480, 55))
        Check 'Размытый код не читается' ($was -gt 300 -and $is -lt $was * 0.1) "тёмных точек $was -> $is"
        $diff = [SkAcceptSettings]::Differ([SkAcceptSettings]::Part($source, $bx + 440, $by + 80, 100, 150),
            [SkAcceptSettings]::Part($edit, 420, 60, 100, 150), 4)
        Check 'Нетронутая клетка совпадает с исходной' ($diff -eq 0) "отличий: $diff"
        $ok = $clip -and $clip.Width -eq $edit.Width -and $clip.Height -eq $edit.Height; $n = 0
        if ($ok) {
            $pasted = [SkAcceptSettings]::Part($clip, 0, 0, $clip.Width, $clip.Height)
            $n = [SkAcceptSettings]::Differ($pasted, [SkAcceptSettings]::Part($edit, 0, 0, $edit.Width, $edit.Height), 4)
        }
        Check 'В буфере та же картинка, что в файле' ($ok -and $n -eq 0) "размер совпал: $([bool]$ok), отличий: $n"
        Copy-Item $saved.FullName "$($out.FullName)\редактор-итог.png"; $edit.Dispose()
    }
    $source.Dispose(); Stop-App
}

Section 'Первый запуск' {
    $run = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run'; $prior = (Get-ItemProperty $run -ErrorAction SilentlyContinue).Shtrihkadr
    $mark = 'HKCU:\Software\Shtrihkadr'; $asked = (Get-ItemProperty $mark -ErrorAction SilentlyContinue).AutostartAsked
    try {
        # Без отметки установщика и прежнего автозапуска: иначе вопрос об автозапуске не задаётся.
        Remove-ItemProperty $mark -Name AutostartAsked -ErrorAction SilentlyContinue; Remove-ItemProperty $run -Name Shtrihkadr -ErrorAction SilentlyContinue
        St-Start 'first' @{ general = @{ theme = 'light'; firstRunDone = $false } }
        Check 'Показана подсказка первого запуска' ((Card-Title 'welcome' 8) -like '*Выберите, что записать'); $text = ById 'CardText-welcome' 2
        $tail = Join-Path (Split-Path (Split-Path $script:Files) -Leaf) (Split-Path $script:Files -Leaf)   # путь показан коротко
        Check 'В подсказке названы папки' ([bool]($text -and $text.Current.Name.Contains($tail))) "$(if ($text) { $text.Current.Name })"
        foreach ($i in 0..2) { Check "Есть действие $i подсказки" ([bool](ById "CardAction-welcome-$i" 2)) }
        Check 'Ничего не записано и не снято' ((-not (ById 'Stop' 0.2)) -and (Videos).Count -eq 0 -and (Pictures).Count -eq 0); Shot 'Первый-запуск'
        Press-Id 'CardAction-welcome-0'; Check 'Ответ запомнен' ([bool](WaitFor { (St-Json).general.firstRunDone } 5))
        Check 'После подсказки спрашивают о запуске вместе с Windows' ((Card-Title 'autostart' 8) -like '*вместе с Windows?'); Shot 'Вопрос-автозапуска'
        foreach ($i in 0..1) { Check "Есть ответ $i об автозапуске" ([bool](ById "CardAction-autostart-$i" 2)) }
        Press-Id 'CardAction-autostart-1'; Check 'Отказ от автозапуска запомнен' ([bool](WaitFor { (St-Json).general.autostartAsked } 5))
        Check 'После отказа автозапуск не включён' (-not (Get-ItemProperty $run -ErrorAction SilentlyContinue).Shtrihkadr); Stop-App; St-Again
        Check 'После перезапуска подсказок нет' (-not (ById 'CardTitle-welcome' 2) -and -not (ById 'CardTitle-autostart' 2)); Stop-App
    } finally {
        if ($null -ne $asked) {
            if (-not (Test-Path $mark)) { [void](New-Item $mark) }
            Set-ItemProperty $mark -Name AutostartAsked -Value $asked -Type DWord
        }
        if ($prior) { Set-ItemProperty $run -Name Shtrihkadr -Value $prior }
        else { Remove-ItemProperty $run -Name Shtrihkadr -ErrorAction SilentlyContinue }
    }
}

Section 'Диагностика без путей и названий окон' {
    try {
        St-Start 'report'; Pick-Scene; Check 'Есть запись для журнала' ([bool](St-Record $script:Files)); St-Settings 'SettingsNavData'
        Press-Id 'SettingsReportShow'; $box = ById 'SettingsReportText' 8
        $report = WaitFor { $v = $box.GetCurrentPattern([System.Windows.Automation.ValuePattern]::Pattern).Current.Value; if ($v -match 'app\.start') { $v } } 8
        Check 'Отчёт содержит журнал' ([bool]$report)
        $encoder = @([regex]::Matches("$report", 'record\.encoder (hardware name=[^\r\n]+|software name=[^\r\n]+ reason=[^\r\n]+)') | ForEach-Object Value)
        Check 'D4: в отчёте кодировщик, который писал ролик' ($encoder.Count -eq 1 -and "$report" -match 'record\.profile') ($encoder -join '; '); $secret = 'Тестовая сцена', $env:USERNAME, 'sk-ui', 'AppData', 'Users', 'Запись_', '.mp4'
        $found = @($secret | Where-Object { "$report" -like "*$_*" })
        Check 'В отчёте нет путей, имён файлов и окон' ($report -and $found.Count -eq 0) ($found -join ', ')
        $log = Get-Content "$($script:Data)\logs\events.log" -Raw -Encoding UTF8; $found = @($secret | Where-Object { "$log" -like "*$_*" })
        Check 'Их нет и в самом журнале' ($log -and $found.Count -eq 0) ($found -join ', '); [System.Windows.Forms.Clipboard]::Clear()
        Press-Id 'SettingsReportCopy'; $clip = WaitFor { [System.Windows.Forms.Clipboard]::GetText() } 5
        Check 'Отчёт копируется' (("$clip" -replace '\s') -eq ("$report" -replace '\s')); Shot 'Диагностика'
        # Окно «Сохранить как» системное и держит поток программы, поэтому нажатие идёт с клавиатуры, а не через UIA.
        $file = Join-Path $env:LOCALAPPDATA "sk-report-$PID.txt"; $typed = $file -replace '([+^%~(){}\[\]])', '{$1}'; Remove-Item $file -ErrorAction SilentlyContinue
        (ById 'SettingsReportSave').SetFocus(); [System.Windows.Forms.SendKeys]::SendWait('{ENTER}'); Start-Sleep -Seconds 2
        [System.Windows.Forms.SendKeys]::SendWait('^a'); [System.Windows.Forms.SendKeys]::SendWait("$typed{ENTER}"); $saved = WaitFor { if (Test-Path $file) { Get-Content $file -Raw -Encoding UTF8 } } 10
        Check 'D4: в сохранённом отчёте та же строка о кодировщике' ($encoder -and "$saved".Contains($encoder[0])) "символов $("$saved".Length)"; Shot 'Диагностика-сохранена'
        Remove-Item $file -ErrorAction SilentlyContinue; St-Close '*Настройки*'
    } finally { Stop-App }
}
