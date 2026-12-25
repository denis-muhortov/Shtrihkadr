# Приёмка A16: клавиатура, имена элементов, занятое сочетание, крупный текст, темы. Подключается из ui-acceptance.ps1.
. "$PSScriptRoot\settings-lib.ps1"

function St-Recall([string]$id) { Keys '^% '; [void](WaitFor { -not (ById $id 0.2) } 5); Keys '^% '; [void](ById $id 5) }
function St-Key([string]$tag, [string]$id) {
    if (-not (St-Reach $id)) { Check "A16 $tag`: $id достижим клавиатурой" $false; return }
    $ring = St-Ring -Fresh
    Check "A16 $tag`: $id клавиатурой, фокус виден" ($ring -ge 40 -and (St-Now).AutomationId -eq $id) "точек $ring"; Keys '{ENTER}'
}
function St-Region { Roots | Where-Object { $_.Current.Name -like 'Выделение области*' } | Select-Object -First 1 }

# Крупный текст и контраст: всё нужное на экране, «Стоп» нажимается настоящим щелчком.
function St-Tour([string]$tag) {
    function St-Visible([string]$what, [string[]]$ids) {
        $lost = St-Offscreen $ids; Check "A16 $tag`: $what целиком на экране" (-not $lost) $lost
        $files = '*Тестовая сцена*', '*.mp4*', '*.png*', '*:\*'; $cut = St-Cut $files
        if ($cut) { Start-Sleep -Seconds 6; $cut = St-Cut $files }  # надпись могла закрыть подсказка, она уходит сама
        Check "A16 $tag`: $what без сокращённых надписей" (-not $cut) $cut
    }
    Pick-Scene; St-Visible 'панель' 'Source', 'Microphone', 'Speaker', 'Record', 'Camera', 'CameraModes', 'More', 'Collapse'; St-Names "панель, $tag"; Shot "A16-$tag-панель"
    Press-Id 'More'; St-Names "меню, $tag"; Keys '{ESC}'
    Press-Id 'Source'  # у вкладки «Окно» строки — названия чужих окон, поэтому надписи проверяются на двух других
    foreach ($tab in 'Screen', 'Region') { Press-Id "SourceTab$tab"; Start-Sleep -Milliseconds 500; St-Visible "выбор источника, $tab" 'SourceTabScreen', 'SourceTabWindow', 'SourceTabRegion', 'SourceMasks', 'SourceSummary', 'SourceDone'; Shot "A16-$tag-источник-$tab" }
    Press-Id 'SourceTabWindow'; Start-Sleep -Milliseconds 700; $lost = St-Offscreen 'SourceSearch', 'SourceSummary', 'SourceDone'; Check "A16 $tag`: список окон целиком на экране" (-not $lost) $lost; St-Names "выбор источника, $tag"; Shot "A16-$tag-источник"; Keys '{ESC}'
    St-Settings 'SettingsNavKeys'; St-Visible 'настройки' 'SettingsTitle', 'SettingsNavData', 'SettingsHotkeystartRecordingChange'
    Shot "A16-$tag-настройки"; St-Close '*Настройки*'; $known = St-Known $script:Files '*.mp4'; Press-Id 'Record'
    Check "A16 $tag`: запись началась" ([bool](ById 'Stop' 10)); St-Names "запись, $tag"
    Press-Id 'Pause'; Check "A16 $tag`: пауза" ([bool](ById 'Resume' 5)); St-Visible 'пауза' 'Resume', 'Stop'; St-Names "пауза, $tag"; Shot "A16-$tag-пауза"
    Press-Id 'Resume'; $n = (Pictures).Count; Press-Id 'Camera'
    Check "A16 $tag`: снимок во время записи" ([bool](WaitFor { (Pictures).Count -gt $n } 8)); [void](Use-Element (ById 'CardClose-shot' 3))
    Press-Id 'Draw'; St-Visible 'палитра' 'InkPen', 'InkUndo', 'InkClear'; St-Names "палитра, $tag"; Shot "A16-$tag-палитра"
    Press-Id 'Draw'; St-Visible 'кнопка «Стоп»' 'Stop'; Shot "A16-$tag-стоп"; $stop = ById 'Stop'
    if ($stop) { St-Click $stop }
    Check "A16 $tag`: щелчок по «Стоп» сохраняет запись" ([bool](St-New $script:Files '*.mp4' $known 30)); [void](ById 'Record' 20)
}

# Панель без источника: готовая надпись видна целиком в обычном виде, у края экрана и после сворачивания.
function St-Label([string]$tag) {
    function St-Whole([string]$where) {
        $title = ById 'SourceTitle' 5; $ok = $title -and $title.Current.Name -eq 'Выбрать источник' -and -not (St-Dotted $title); $cut = St-Cut; $lost = St-Offscreen 'Source', 'Record', 'More', 'Collapse'
        Check "A16 $tag`: «Выбрать источник» целиком $where" ($ok -and -not $cut -and -not $lost) "ширина $(if ($title) { [int]$title.Current.BoundingRectangle.Width }); сокращено: $cut; за краем: $lost"
    }
    [void][Native]::SetCursorPos(5, 900); St-Whole 'на панели'; Shot "A16-$tag-без-источника"
    Front-Window @(St-Root 'Grip')[0]; (ById 'Grip').SetFocus(); [System.Windows.Forms.SendKeys]::SendWait('+{RIGHT 60}'); Start-Sleep -Milliseconds 700; St-Whole 'у правого края'; Shot "A16-$tag-у-края"
    Press-Id 'Collapse'; [void](ById 'Expand' 5); Press-Id 'Expand'; [void](ById 'Source' 5); Start-Sleep -Milliseconds 500; St-Whole 'после сворачивания'
}
# Название окна пользователя сокращается, но полностью доступно по имени. Заодно видно, что проверка надписей умеет находить многоточие.
function St-LongName([string]$tag) {
    $long = 'Окно с очень длинным названием, которое на панели целиком не помещается'
    $extra = Start-Process powershell -PassThru -ArgumentList '-NoProfile', '-WindowStyle', 'Hidden', '-ExecutionPolicy', 'Bypass', '-File', 'scripts\ci\test-window.ps1', '-Title', "`"$long`"", '-X', '260', '-Y', '200'
    try {
        # Новое окно забирает ввод, и открытый раньше выбор источника закрылся бы.
        $byProcess = St-Condition $UIA::ProcessIdProperty $extra.Id; [void](WaitFor { $UIA::RootElement.FindFirst([System.Windows.Automation.TreeScope]::Children, $byProcess) } 20); Start-Sleep -Milliseconds 700
        Press-Id 'Source'; Press-Id 'SourceTabWindow'; $row = WaitFor { $r = Search-Like 'SourceWindow' "*$long*"; if (-not $r) { [void](Use-Element (ById 'SourceRefresh' 0.2)) }; $r } 20
        [void](Use-Element $row); Start-Sleep -Milliseconds 500; [void](Use-Element (ById 'SourceDone' 2)); Start-Sleep -Milliseconds 700; $title = ById 'SourceTitle' 3; Shot "A16-$tag-длинное-имя"
        Check "A16 $tag`: длинное название сокращено, полное доступно" ($title -and (St-Dotted $title) -and (ById 'Source').Current.Name -like "*$long*" -and -not (St-Offscreen 'Source', 'Record', 'More', 'Collapse')) "$((ById 'Source').Current.Name)"
    } finally { if (-not $extra.HasExited) { $extra.Kill() } }
}

Section 'A16 · Клавиатура и фокус' {
    Unchecked 'A16: экранный диктор' 'речь Narrator здесь не проверить; проверяются только имена элементов'; $done = $false
    try {
        # Из трея: сочетание свёрнутой панели оставило бы клавиатуру на «Свернуть».
        St-Start 'a16k'; [void][Native]::SetCursorPos(5, 900); Press-Id 'More'; Press-Id 'MoreHide'; [void](WaitFor { -not (ById 'Record' 0.2) } 5); Keys '^% '; [void](ById 'Record' 5)
        Check 'После вызова панели из трея фокус на источнике' ([bool](WaitFor { (St-Focused) -eq 'Source' } 4)) (St-Focused)
        Keys '{TAB}'; Keys '+{TAB}'  # рамку проверяем у фокуса, пришедшего с клавиатуры
        $order = 'Source', 'Microphone', 'Speaker', 'Record', 'Camera', 'CameraModes', 'More', 'Collapse', 'Grip'; $seen = @(); $faint = @(); $left = @()
        for ($i = 0; $i -lt $order.Count; $i++) {
            $element = [System.Windows.Automation.AutomationElement]::FocusedElement; $id = $element.Current.AutomationId; $b = $element.Current.BoundingRectangle
            $seen += $id; $left += $b.X; $lit = [SkAcceptSettings]::Screen($b.X - 5, $b.Y - 5, $b.Width + 10, $b.Height + 10)
            if ($id -eq 'Record') { Shot 'A16-фокус' }; Keys '{TAB}'; $plain = [SkAcceptSettings]::Screen($b.X - 5, $b.Y - 5, $b.Width + 10, $b.Height + 10)
            $n = [SkAcceptSettings]::Differ($lit, $plain, 40); if ($n -lt 40) { $faint += "$id=$n" }
        }
        Check 'Tab обходит панель по порядку и по кругу' (($seen -join ',') -eq ($order -join ',') -and (St-Focused) -eq 'Source') ($seen -join ',')
        $sorted = @($left[0..7] | Sort-Object)
        Check 'Порядок Tab совпадает с порядком на экране' (($left[0..7] -join ',') -eq ($sorted -join ',')) ($left -join ',')
        Check 'Фокус виден на каждой кнопке' ($seen.Count -eq 9 -and $faint.Count -eq 0) ($faint -join '; ')
        $back = @(for ($i = 0; $i -lt 9; $i++) { Keys '+{TAB}'; St-Focused }); $expected = 'Grip,Collapse,More,CameraModes,Camera,Record,Speaker,Microphone,Source'
        Check 'Shift+Tab идёт в обратном порядке' (($back -join ',') -eq $expected) ($back -join ','); $unnamed = @(Unnamed)
        Check 'У всех элементов панели есть имена' ($unnamed.Count -eq 0) ($unnamed -join '; ')

        St-Focus 'Microphone'; $name = { (ById 'Microphone').Current.Name }; $first = & $name; Keys ' '; $second = & $name; Keys '{ENTER}'; $third = & $name
        Check 'Пробел переключает микрофон' ($first -ne $second) "$first -> $second"
        Check 'Enter переключает микрофон обратно' ($third -eq $first) "$second -> $third"
        foreach ($case in @('More', '{ENTER}', 'MoreExit'), @('More', ' ', 'MoreExit'), @('CameraModes', '{ENTER}', 'ShotMonitor')) {
            $button, $key, $item = $case; $label = "$button, $(if ($key -eq ' ') { 'пробел' } else { 'Enter' })"; St-Focus $button; Keys $key
            Check "Меню открывается: $label" ([bool](ById $item 4)); Keys '{ESC}'; Check "Esc закрывает меню: $label" ([bool](WaitFor { -not (ById $item 0.2) } 4))
            Check "Фокус вернулся на кнопку: $label" ([bool](WaitFor { (St-Focused) -eq $button } 3)) (St-Focused)
        }
        St-Focus 'Source'; Keys '{ENTER}'; Check 'Enter открывает выбор источника' ([bool](ById 'SourceTabWindow' 6)); Keys '{ESC}'
        Check 'Esc закрывает выбор и возвращает фокус' ([bool](WaitFor { (St-Focused) -eq 'Source' } 5)) (St-Focused); Stop-App; $done = $true
    } finally { St-Clean $done 'A16-фокус' }
}

Section 'A16 · Основные действия клавиатурой в обеих темах' {
    foreach ($theme in 'light', 'dark') {
        $done = $false
        try {
            St-Start "a16m-$theme" @{ general = @{ theme = $theme; firstRunDone = $true; autostartAsked = $true } }; [void][Native]::SetCursorPos(5, 900); St-Recall 'Record'
            St-Key $theme 'Source'; [void](ById 'SourceTabWindow' 6); [void](St-Reach 'SourceTabScreen'); Keys '{RIGHT}'
            Check "A16 $theme`: вкладка «Окно» выбрана стрелкой" ((St-Now).AutomationId -eq 'SourceTabWindow' -and (ById 'SourceSearch' 5)) (St-Now).AutomationId
            [void](WaitFor { Search-Like 'SourceWindow' '*Тестовая сцена*' } 10); [void](St-Reach 'SourceSearch'); Keys '{DOWN}'
            $row = (St-Now).AutomationId -like 'SourceWindow*'; Check "A16 $theme`: стрелка вниз ведёт из поиска в список" $row (St-Now).AutomationId; Keys '{HOME}'
            $trail = @((St-Now).Name)
            for ($i = 0; $i -lt 12 -and (St-Now).Name -notlike '*Тестовая сцена*'; $i++) { Keys '{DOWN}'; $trail += (St-Now).Name }
            Shot "A16-$theme-выбор-окна"; Write-Host "Строки списка: $($trail -join ' > ')"; Keys '{ENTER}'; $chosen = WaitFor { (St-Now).Name -like '*Тестовая сцена*выбрано' } 3
            Check "A16 $theme`: окно выбрано клавиатурой" ($row -and $chosen) (St-Now).Name; St-Key $theme 'SourceDone'; [void](WaitFor { -not (ById 'SourceDone' 0.2) } 5)
            St-Key $theme 'Record'; Check "A16 $theme`: запись началась" ([bool](ById 'Stop' 10))
            St-Key $theme 'Pause'; Check "A16 $theme`: пауза" ([bool](ById 'Resume' 5))
            St-Key $theme 'Resume'; Check "A16 $theme`: продолжение" ([bool](ById 'Pause' 5))
            $n = (Pictures).Count; St-Key $theme 'Camera'; Check "A16 $theme`: снимок" ([bool](WaitFor { (Pictures).Count -gt $n } 8))
            St-Key $theme 'Draw'; Check "A16 $theme`: палитра" ([bool](ById 'InkPen' 5)); Keys '{ESC}'
            Check "A16 $theme`: Esc закрывает палитру" ([bool](WaitFor { -not (ById 'InkPen' 0.2) } 5))
            St-Recall 'Pause'  # ввод остался вне панели: она вызывается сочетанием
            $known = St-Known $script:Files '*.mp4'; St-Key $theme 'Stop'
            Check "A16 $theme`: «Стоп» сохраняет запись" ([bool](St-New $script:Files '*.mp4' $known 30)); [void](ById 'Record' 30); Stop-App; $done = $true
        } finally { St-Clean $done "A16-$theme" }
    }
}

Section 'A16 · Фокус после действий' {
    $done = $false; $folder = Join-Path $env:LOCALAPPDATA 'sk-a16-видео'; New-Item -ItemType Directory -Force $folder | Out-Null
    $key = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run'; $run = { (Get-ItemProperty $key -ErrorAction SilentlyContinue).Shtrihkadr }; $prior = & $run
    try {
        St-Start 'a16f' @{ folders = @{ mode = 'separate'; videos = $folder }; video = @{ countdown = 5 }; general = @{ theme = 'light'; firstRunDone = $false; autostartAsked = $true } }; [void][Native]::SetCursorPos(5, 900); St-Recall 'Record'
        [void](St-Reach 'Collapse'); Keys '{ENTER}'
        Check 'Фокус: панель свёрнута, клавиатура на «Развернуть»' ([bool](WaitFor { (St-Focused) -eq 'Expand' } 4)) (St-Focused); Keys '{ENTER}'
        Check 'Фокус: панель развёрнута, клавиатура на «Свернуть»' ([bool](WaitFor { (St-Focused) -eq 'Collapse' } 4)) (St-Focused)
        Check 'Фокус: подсказка первого запуска на экране' ([bool](ById 'CardClose-welcome' 5)); St-Monitor-Shot; $ok = ById 'CardClose-shot' 10; St-Recall 'Record'; Keys '{F6}'
        $ok = $ok -and (St-Reach 'CardClose-shot'); Keys '{ENTER}'; [void](WaitFor { -not (ById 'CardClose-shot' 0.2) } 5)
        Check 'Фокус: закрытая карточка отдала клавиатуру крестику соседней' ($ok -and [bool](WaitFor { (St-Focused) -eq 'CardClose-welcome' } 4)) (St-Focused); Keys '{ENTER}'

        Pick-Scene; St-Recall 'Record'; $ok = St-Reach 'Record'; Keys '{ENTER}'
        Check 'Фокус: при отсчёте клавиатура на «Отменить»' ($ok -and [bool](WaitFor { (St-Focused) -eq 'CountdownCancel' } 4)) (St-Focused); Keys '{ENTER}'
        Check 'Фокус: после отмены отсчёта клавиатура не на «Запись»' ([bool](WaitFor { (St-Focused) -eq 'Source' } 4)) (St-Focused)

        Front-Window $sceneWindow; $scene = $sceneWindow.Current.ProcessId; Keys '^%d'; Check 'Фокус: палитра открыта сочетанием' ([bool](ById 'InkPen' 8))
        $r = Scene-Rect; Drag ($r.X + 340) ($r.Y + 480) ($r.X + 470) ($r.Y + 540); Keys '{ESC}'; [void](WaitFor { -not (ById 'InkPen' 0.2) } 5)
        Check 'Фокус: после Esc с рисунком клавиатура снова у программы' ([bool](WaitFor { (St-Now).ProcessId -eq $scene } 4)) "процесс $((St-Now).ProcessId), сцена $scene"

        St-Settings 'SettingsNavStorage'; Front-Window @(St-Root 'SettingsTitle')[0]; [void](St-Reach 'SettingsFolderVideoRestore'); Keys '{ENTER}'
        Check 'Фокус: после «Вернуть стандартную» клавиатура на «Выбрать»' ([bool](WaitFor { (St-Focused) -eq 'SettingsFolderVideoChoose' } 4)) (St-Focused)
        Check 'Фокус: стандартная папка возвращена' ([bool](WaitFor { -not (St-Json).folders.videos } 5))
        Press-Id 'SettingsNavGeneral'; [void](WaitFor { $t = ById 'SettingsAutostart' 1; $t -and $t.Current.IsEnabled } 8); [void](St-Reach 'SettingsAutostart'); Keys ' '
        Check 'Фокус: пробел включает автозапуск' ([bool](WaitFor { & $run } 8)); Check 'Фокус: переключатель не отпустил клавиатуру' ((St-Focused) -eq 'SettingsAutostart') (St-Focused)
        Keys ' '; Check 'Фокус: второй пробел выключает автозапуск' ([bool](WaitFor { -not (& $run) } 8)); St-Close '*Настройки*'; Stop-App; $done = $true
    } finally { St-Clean $done 'A16-после-действий'; Remove-Item $folder -Recurse -Force -ErrorAction SilentlyContinue
        if (-not $prior) { Remove-ItemProperty $key -Name Shtrihkadr -ErrorAction SilentlyContinue }
    }
}

Section 'A16 · Редакторы без мыши' {
    $done = $false
    try {
        St-Start 'a16e'; [void][Native]::SetCursorPos(5, 900); Pick-Scene; Press-Id 'More'; Press-Id 'MoreMasks'
        if (-not (ById 'MaskCanvas' 10)) { throw 'Редактор масок не открылся' }; Front-Window @(St-Root 'MaskCanvas')[0]
        $ok = St-Reach 'MaskAdd'; Keys '{ENTER}'; Check 'Маски без мыши: участок добавлен, клавиатура на нём' ($ok -and [bool](WaitFor { (St-Focused) -like 'MaskItem*' } 4)) (St-Focused)
        Keys '+{DOWN}'; Keys '^+{RIGHT}'; Shot 'A16-маски-клавиатурой'; $ok = St-Reach 'MaskApply'; Keys '{ENTER}'
        Check 'Маски без мыши: применены' ($ok -and [bool](WaitFor { -not (ById 'MaskCanvas' 0.2) } 8)); Check 'Маски без мыши: щит на панели' ([bool](ById 'Masks' 5))
        Press-Id 'Record'; [void](ById 'Stop' 10); $known = St-Known $script:Files '*.png'; Press-Id 'Camera'; $original = St-New $script:Files '*.png' $known
        Check 'Маски без мыши: снимок кадра с плашкой сохранён' ([bool]$original); [void](St-Stop $script:Files); Stop-App

        St-Start 'a16e'; Pick-Scene; Press-Id 'CameraModes'; Press-Id 'ShotCurrent'; $original = St-New $script:Files '*.png' @()
        if (-not $original) { throw 'Исходный снимок не сохранён' }; Press-Id 'CardAction-shot-1'
        if (-not (ById 'ShotCanvas' 10)) { throw 'Редактор снимка не открылся' }; Front-Window @(St-Root 'ShotCanvas')[0]
        $ok = St-Reach 'ShotPlate'; Keys ' '; Check 'Снимок без мыши: плашка выбрана' ($ok -and [bool](ById 'ShotMaskAdd' 4)); $ok = St-Reach 'ShotMaskAdd'; Keys '{ENTER}'
        Check 'Снимок без мыши: участок добавлен, клавиатура на снимке' ($ok -and [bool](WaitFor { (St-Focused) -eq 'ShotCanvas' } 4)) (St-Focused)
        Keys '+{DOWN}'; Keys '^+{RIGHT}'; Shot 'A16-снимок-клавиатурой'; if (ById 'ShotReviewed' 0.5) { [void](St-Reach 'ShotReviewed'); Keys ' ' }
        [System.Windows.Forms.Clipboard]::Clear(); [void](St-Reach 'ShotCopy'); Keys '{ENTER}'; $clip = WaitFor { [System.Windows.Forms.Clipboard]::GetImage() } 10
        Check 'Снимок без мыши: скопирован' ([bool]$clip); Check 'Фокус: после копирования остался на «Скопировать»' ([bool](WaitFor { (St-Focused) -eq 'ShotCopy' } 4)) (St-Focused)
        $known = St-Known $script:Files '*.png'; [void](St-Reach 'ShotSave'); Keys '{ENTER}'; $saved = St-New $script:Files '*.png' $known; Check 'Снимок без мыши: сохранён' ([bool]$saved)
        Check 'Фокус: после сохранения остался на «Сохранить»' ([bool](WaitFor { (St-Focused) -eq 'ShotSave' } 4)) (St-Focused); Keys '{ESC}'; Keys '{ESC}'
        Check 'Снимок без мыши: сохранённый закрыт клавишей Esc без вопроса' ([bool](WaitFor { -not (ById 'ShotCanvas' 0.2) } 5))
        if ($saved) {
            $a = New-Object System.Drawing.Bitmap $original.FullName; $b = New-Object System.Drawing.Bitmap $saved.FullName; $all = $a.Width * $a.Height
            $n = [SkAcceptSettings]::Differ([SkAcceptSettings]::Part($a, 0, 0, $a.Width, $a.Height), [SkAcceptSettings]::Part($b, 0, 0, $b.Width, $b.Height), 24)
            Check 'Снимок без мыши: плашка закрыла участок и только его' ($n -gt $all * 0.01 -and $n -lt $all * 0.06) "изменено точек $n из $all"; $a.Dispose(); $b.Dispose()
        }
        Stop-App; $done = $true
    } finally { St-Clean $done 'A16-редакторы' }
}

Section 'A16 · Занятое сочетание' {
    $mine = [SkAcceptSettings]::RegisterHotKey([IntPtr]::Zero, 0x5151, 3, 0x52)  # Ctrl+Alt+R
    $done = $false
    try {
        Check 'Сценарий занял Ctrl+Alt+R' $mine; St-Start 'a16h'
        Check 'О занятом сочетании сказано при запуске' ((Card-Title 'hotkeys' 8) -like '*Сочетание занято'); $text = ById 'CardText-hotkeys' 2
        Check 'Названы сочетание и команда' ([bool]($text -and $text.Current.Name -like '*Ctrl+Alt+R*Начать запись*')) "$(if ($text) { $text.Current.Name })"
        Shot 'A16-занято'; Press-Id 'CardAction-hotkeys-0'; Check 'Настройки клавиш объясняют конфликт' ([bool](ByName 'Сочетание занято' 8))
        $condition = St-Condition $UIA::NameProperty 'Сочетание занято'
        $busy = @(St-Root 'SettingsTitle' | ForEach-Object { $_.FindAll($Descendants, $condition) })
        Check 'Занятым отмечено только одно сочетание' ($busy.Count -eq 1) "отметок: $($busy.Count)"; Shot 'A16-занято-настройки'; St-Close '*Настройки*'
        Keys '^% '; Check 'Ctrl+Alt+Space сворачивает панель' ([bool](ById 'Expand' 5) -and -not (ById 'Record' 0.2)); Keys '^% '
        Check 'Ctrl+Alt+Space разворачивает панель' ([bool](ById 'Record' 5)); $first = (ById 'Microphone').Current.Name; Keys '^%m'
        Check 'Ctrl+Alt+M работает' ([bool](WaitFor { (ById 'Microphone').Current.Name -ne $first } 5))
        Pick-Scene; Press-Id 'Record'; Check 'Под конфликтом запись начинается кнопкой' ([bool](ById 'Stop' 10))
        Keys '^%p'; Check 'Под конфликтом Ctrl+Alt+P ставит паузу' ([bool](ById 'Resume' 5))
        Keys '^%p'; Check 'Под конфликтом Ctrl+Alt+P продолжает' ([bool](ById 'Pause' 5))
        $n = (Pictures).Count; Keys '^%c'; Check 'Под конфликтом Ctrl+Alt+C снимает кадр' ([bool](WaitFor { (Pictures).Count -gt $n } 8))
        Keys '^%d'; Check 'Под конфликтом Ctrl+Alt+D открывает рисование' ([bool](ById 'InkPen' 5))
        Keys '^%d'; Check 'Под конфликтом Ctrl+Alt+D закрывает рисование' ([bool](WaitFor { -not (ById 'InkPen' 0.2) } 5))
        Keys '^%a'; Check 'Под конфликтом Ctrl+Alt+A открывает выделение' ([bool](WaitFor { St-Region } 5)); Keys '{ESC}'; [void](WaitFor { -not (St-Region) } 5)
        $known = St-Known $script:Files '*.mp4'; Keys '^%s'; Check 'Под конфликтом Ctrl+Alt+S сохраняет' ([bool](St-New $script:Files '*.mp4' $known 30))
        [void](ById 'Record' 30)  # файл появляется раньше, чем запись закрыта, а --quit во время записи не действует
        Stop-App; $done = $true
    } finally { St-Clean $done 'A16-занято'; [void][SkAcceptSettings]::UnregisterHotKey([IntPtr]::Zero, 0x5151) }
}

Section 'A16 · Крупный текст 150 %' {
    $key = 'HKCU:\Software\Microsoft\Accessibility'; $prior = (Get-ItemProperty $key -ErrorAction SilentlyContinue).TextScaleFactor
    $done = $false
    try {
        Set-ItemProperty $key -Name TextScaleFactor -Value 100 -Type DWord -ErrorAction SilentlyContinue; St-Start 'a16t'; St-Label 'обычный-текст'; St-LongName 'обычный-текст'; St-Settings 'SettingsNavGeneral'
        $small = (ById 'SettingsTitle').Current.BoundingRectangle.Height; St-Close '*Настройки*'; Stop-App
        if (-not (Test-Path $key)) { [void](New-Item $key -Force) }; Set-ItemProperty $key -Name TextScaleFactor -Value 150 -Type DWord; St-Again
        St-Settings 'SettingsNavGeneral'; $large = (ById 'SettingsTitle').Current.BoundingRectangle.Height; St-Close '*Настройки*'
        Check 'Крупный текст действует на программу' ($large -gt $small * 1.25) "высота заголовка $small -> $large"; St-Tour 'крупный-текст'; Stop-App
        St-Start 'a16t'; St-Label 'крупный-текст'; St-LongName 'крупный-текст'; Stop-App
        St-Start 'a16t' @{ general = @{ theme = 'dark'; firstRunDone = $true; autostartAsked = $true } }; St-Label 'крупный-текст-тёмная'; Stop-App; $done = $true
    } finally {
        St-Clean $done 'A16-крупный-текст'
        if ($prior) { Set-ItemProperty $key -Name TextScaleFactor -Value $prior -Type DWord }
        else { Remove-ItemProperty $key -Name TextScaleFactor -ErrorAction SilentlyContinue }
    }
}

# Размер меняют, не закрывая программу: окно панели обязано догнать текст, когда бы XAML его ни пересчитал.
Section 'A16 · Размер текста на ходу' {
    $key = 'HKCU:\Software\Microsoft\Accessibility'; $prior = (Get-ItemProperty $key -ErrorAction SilentlyContinue).TextScaleFactor; $done = $false
    $panel = { @(St-Root 'Grip')[0].Current.BoundingRectangle.Width }; $line = { (ById 'SourceTitle').Current.BoundingRectangle.Height }
    try {
        if (-not (Test-Path $key)) { [void](New-Item $key -Force) }; Set-ItemProperty $key -Name TextScaleFactor -Value 100 -Type DWord
        St-Start 'a16l'; $width = & $panel; $height = & $line
        foreach ($round in 1..3) {
            Set-ItemProperty $key -Name TextScaleFactor -Value 150 -Type DWord
            if (-not (WaitFor { (& $line) -gt $height * 1.25 } 8)) { Unchecked 'A16: размер текста на ходу' 'Windows не сообщила программе о смене размера'; break }
            $cut = WaitFor { if (-not (St-Offscreen 'Source', 'Microphone', 'Speaker', 'Record', 'Camera', 'CameraModes', 'More', 'Collapse')) { 'нет' } } 4
            Check "A16: после 150 % на ходу кнопки панели видны, раз $round" ([bool]$cut) "ширина $width -> $(& $panel)"
            if ($round -eq 1) { Shot 'A16-текст-на-ходу' }
            Set-ItemProperty $key -Name TextScaleFactor -Value 100 -Type DWord
            Check "A16: после возврата к 100 % нет лишнего отступа, раз $round" ([bool](WaitFor { [Math]::Abs((& $panel) - $width) -le 2 } 8)) "ширина $width -> $(& $panel)"
        }
        Stop-App; $done = $true
    } finally {
        St-Clean $done 'A16-на-ходу'
        if ($prior) { Set-ItemProperty $key -Name TextScaleFactor -Value $prior -Type DWord } else { Remove-ItemProperty $key -Name TextScaleFactor -ErrorAction SilentlyContinue }
    }
}

Section 'A16 · Контрастная тема' {
    $prior = [SkAcceptSettings]::ContrastFlags()
    $done = $false
    try {
        [void][SkAcceptSettings]::SetContrast($prior -bor 1); Start-Sleep 4
        Check 'Контрастная тема включена в Windows' (([SkAcceptSettings]::ContrastFlags() -band 1) -eq 1); St-Start 'a16c'
        $b = @(St-Root 'Record')[0].Current.BoundingRectangle; $pixels = [SkAcceptSettings]::Screen($b.X, $b.Y, $b.Width, $b.Height)
        $base = [SkAcceptSettings]::WindowColor(); $share = [SkAcceptSettings]::Like($pixels, $base, 6) / [Math]::Max(1, $pixels.Length)
        Check 'Панель перешла на системные цвета' ($base -ne 0xFFFFFF -and $share -gt 0.4) ('цвета окна {0:X6} на панели {1:p0}' -f $base, $share); St-Label 'контраст'; St-Tour 'контраст'; Stop-App; $done = $true
    } finally {
        St-Clean $done 'A16-контраст'; [void][SkAcceptSettings]::SetContrast($prior); Start-Sleep 3
    }
}
