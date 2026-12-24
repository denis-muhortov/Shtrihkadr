# Приёмка D3: редактор снимка после сохранения и копирования. Подключается из ui-acceptance.ps1.
. "$PSScriptRoot\settings-lib.ps1"

function Ed-Status { $s = ById 'ShotStatus' 1; if ($s) { $s.Current.Name } else { '' } }
function Ed-Says([string]$like) { [bool](WaitFor { (Ed-Status) -like $like } 5) }
function Ed-Front { Front-Window @(St-Root 'ShotCanvas')[0] }
function Ed-Draw([double]$level) {
    [void](Use-Element (ById 'CardClose-shot' 0.3))  # при 150 % карточка сохранённого снимка ложится на холст
    $c = (ById 'ShotCanvas').Current.BoundingRectangle
    Drag ($c.X + $c.Width * 0.35) ($c.Y + $c.Height * $level) ($c.X + $c.Width * 0.6) ($c.Y + $c.Height * $level)
}
# Новые файлы после действия. Ждёт первый и ещё немного: лишний файл успел бы появиться.
function Ed-Files([scriptblock]$edAct) {
    $edKnown = St-Known $script:Files '*.png'; $null = & $edAct; [void](St-New $script:Files '*.png' $edKnown); Start-Sleep -Milliseconds 900
    @(St-Files $script:Files '*.png' | Where-Object { $_.FullName -notin $edKnown })
}
function Ed-Differ([string]$one, [string]$two) {
    $a = New-Object System.Drawing.Bitmap $one; $b = New-Object System.Drawing.Bitmap $two
    try { [SkAcceptSettings]::Differ([SkAcceptSettings]::Part($a, 0, 0, $a.Width, $a.Height), [SkAcceptSettings]::Part($b, 0, 0, $b.Width, $b.Height), 24) }
    finally { $a.Dispose(); $b.Dispose() }
}
# Вход «Разметить копию»: кадр уже в файле, правится его копия.
function Ed-Copy([string]$name, [hashtable]$more = @{}) {
    St-Start $name $more; [void][Native]::SetCursorPos(5, 900); Pick-Scene; Press-Id 'CameraModes'; Press-Id 'ShotCurrent'
    $file = St-New $script:Files '*.png' @(); if (-not $file) { throw 'Исходный снимок не сохранён' }
    Press-Id 'CardAction-shot-1'; if (-not (ById 'ShotCanvas' 10)) { throw 'Редактор снимка не открылся' }; Start-Sleep -Milliseconds 700; Ed-Front; $file
}
# Вход «Проверять перед сохранением» во время записи: снимок ждёт в карточке у панели.
function Ed-Review {
    Press-Id 'Camera'; [void](Card-Title 'review' 8); Press-Id 'CardAction-review-0'
    if (-not (ById 'ShotCanvas' 10)) { throw 'Проверка снимка не открылась' }; Start-Sleep -Milliseconds 700
}
function Ed-Asks { [bool](ById 'PrimaryButton' 5) }
# «Отмена» в вопросе о закрытии: он уходит, а клавиатура снова работает в редакторе без щелчка мышью.
# Ctrl+Z при открытом вопросе достаётся вопросу: правка должна уцелеть, это видно по следующему файлу.
function Ed-Stay {
    Keys '^z'; Keys '{ESC}'; $edGone = [bool](WaitFor { -not (ById 'PrimaryButton' 0.2) } 5); Check 'D3: Esc убирает вопрос о закрытии' $edGone
    $edOn = WaitFor { $f = St-Focused; if ($f -match '^(Shot|Tool|Mask)') { $f } } 5
    Check 'D3: после отказа фокус в редакторе' ([bool]$edOn) "$(St-Now | ForEach-Object { "$($_.ControlType.ProgrammaticName) $($_.AutomationId) $($_.ClassName)" })"
}

Section 'D3 · Сохранение не закрывает редактор' {
    $done = $false
    try {
        $original = Ed-Copy 'd3'; $hash = (Get-FileHash $original.FullName).Hash; Ed-Draw 0.3
        $ok = St-Reach 'ShotSave'; $new = Ed-Files { Keys '{ENTER}' }
        Check 'D3: Enter на «Сохранить» даёт один файл' ($ok -and $new.Count -eq 1) "новых $($new.Count)"
        Check 'D3: редактор остался открыт' ([bool](ById 'ShotCanvas' 2)); Check 'D3: сохранение подтверждено' (Ed-Says 'Снимок сохранён*') (Ed-Status)
        Check 'D3: фокус вернулся на «Сохранить»' ([bool](WaitFor { (St-Focused) -eq 'ShotSave' } 4)) (St-Focused); Shot 'D3-сохранено'
        $ring = St-Ring; Check 'D3: рамка фокуса на «Сохранить» видна' ($ring -ge 40) "точек $ring"
        $new = Ed-Files { Keys '{ENTER}' }; Check 'D3: повторный Enter даёт ещё один файл' ($new.Count -eq 1 -and (St-Focused) -eq 'ShotSave') "новых $($new.Count), фокус $(St-Focused)"

        [System.Windows.Forms.Clipboard]::Clear(); $count = (St-Files $script:Files '*.png').Count; $ok = St-Reach 'ShotCopy'; Keys '{ENTER}'
        Check 'D3: Enter на «Скопировать» кладёт снимок в буфер' ($ok -and [bool](WaitFor { [System.Windows.Forms.Clipboard]::GetImage() } 10))
        Check 'D3: копирование подтверждено' (Ed-Says 'Снимок скопирован*') (Ed-Status)
        Check 'D3: фокус вернулся на «Скопировать»' ([bool](WaitFor { (St-Focused) -eq 'ShotCopy' } 4)) (St-Focused)
        Check 'D3: копирование не создало файлов' ((St-Files $script:Files '*.png').Count -eq $count)

        $new = Ed-Files { Keys '^s' }; Check 'D3: Ctrl+S даёт один файл' ($new.Count -eq 1) "новых $($new.Count)"
        Check 'D3: после Ctrl+S фокус там же, где был' ([bool](WaitFor { (St-Focused) -eq 'ShotCopy' } 4)) (St-Focused)
        [System.Windows.Forms.Clipboard]::Clear(); Keys '^c'; Check 'D3: Ctrl+C кладёт снимок в буфер' ([bool](WaitFor { [System.Windows.Forms.Clipboard]::GetImage() } 10))
        $new = Ed-Files { St-Click (ById 'ShotSave') }; Check 'D3: щелчок по «Сохранить» даёт один файл, окно открыто' ($new.Count -eq 1 -and [bool](ById 'ShotCanvas' 2)) "новых $($new.Count)"
        # Tab уходит следом за Enter: успеет ли запись файла раньше, неважно, фокус у «Сохранить» остаться не должен.
        [void](St-Reach 'ShotSave'); $new = Ed-Files { [System.Windows.Forms.SendKeys]::SendWait('{ENTER}{TAB}') }
        Check 'D3: уведённый фокус не возвращается' ($new.Count -eq 1 -and (St-Focused) -ne 'ShotSave') "новых $($new.Count), фокус $(St-Focused)"
        # Клавишу держат дольше, чем пишется файл: каждый повтор пришёлся бы уже на свободную кнопку.
        [void](St-Reach 'ShotSave'); $new = Ed-Files { [SkAcceptSettings]::Hold(0, 0x0D, 6, 500) }; Check 'D3: удержание Enter даёт один файл' ($new.Count -eq 1) "новых $($new.Count)"
        $new = Ed-Files { [SkAcceptSettings]::Hold(0x11, 0x53, 6, 500) }; Check 'D3: удержание Ctrl+S даёт один файл' ($new.Count -eq 1) "новых $($new.Count)"
        Check 'D3: исходный файл не изменён' ((Get-FileHash $original.FullName).Hash -eq $hash)
        Check 'D3: сохранённый снимок закрывается без вопроса' (Close-Shot); Stop-App; $done = $true
    } finally { St-Clean $done 'D3-сохранение' }
}

Section 'D3 · Правки после сохранения' {
    $done = $false
    try {
        [void](Ed-Copy 'd3e'); Ed-Draw 0.3; $first = @(Ed-Files { Keys '^s' }); Check 'D3: первый вариант сохранён' ($first.Count -eq 1); Ed-Draw 0.6
        Check 'D3: с новой правкой окно спрашивает' (-not (Close-Shot 2) -and (Ed-Asks)); Shot 'D3-вопрос'; Ed-Stay
        Check 'D3: отказ от закрытия оставляет правку' ([bool](ById 'ShotCanvas' 2)); $second = @(Ed-Files { Keys '^s' })
        $n = if ($first -and $second) { Ed-Differ $first[0].FullName $second[0].FullName } else { 0 }
        Check 'D3: новая правка попала в следующий файл' ($second.Count -eq 1 -and $n -gt 50) "отличается точек $n"
        Check 'D3: после сохранения вопроса нет' (Close-Shot); Stop-App; $done = $true
    } finally { St-Clean $done 'D3-правки' }
}

# Папку подменяет файл с тем же именем: создать её программа не может. Ответ на первый запрос приходит уже после новой правки.
Section 'D3 · Папка недоступна' {
    $done = $false
    try {
        [void](Ed-Copy 'd3f'); Ed-Draw 0.3; Remove-Item $script:Files -Recurse -Force; [void](New-Item -ItemType File $script:Files)
        [void](St-Reach 'ShotSave'); Keys '{ENTER}'; Check 'D3: об отказе сказано в редакторе' (Ed-Says 'Снимок не сохранён*') (Ed-Status)
        $title = Card-Title 'folder-editor' 5; Check 'D3: причина и повтор у панели' ($title -like '*Снимок не сохранён') $title
        Check 'D3: после отказа редактор открыт, фокус на «Сохранить»' ([bool](ById 'ShotCanvas' 2) -and [bool](WaitFor { (St-Focused) -eq 'ShotSave' } 4)) (St-Focused); Shot 'D3-отказ'
        Ed-Draw 0.6; Remove-Item $script:Files -Force; [void](New-Item -ItemType Directory $script:Files)
        $late = @(Ed-Files { Press-Id 'CardAction-folder-editor-0' }); Check 'D3: повтор сохраняет прежний вариант одним файлом' ($late.Count -eq 1) "новых $($late.Count)"
        Check 'D3: новая правка не выдана за сохранённую' (Ed-Says 'Сохранён прежний вариант*') (Ed-Status); Shot 'D3-поздний-ответ'
        Check 'D3: окно с новой правкой спрашивает' (-not (Close-Shot 2) -and (Ed-Asks)); Ed-Stay; $full = @(Ed-Files { Keys '^s' })
        $n = if ($late -and $full) { Ed-Differ $late[0].FullName $full[0].FullName } else { 0 }
        Check 'D3: новая правка сохранена отдельно' ($full.Count -eq 1 -and $n -gt 50) "отличается точек $n"; Check 'D3: окно закрывается без вопроса' (Close-Shot); Stop-App; $done = $true
    } finally { St-Clean $done 'D3-папка' }
}

# Новые правки уже скопированы, а в файл дописывается вариант без них: сохранёнными их считать нельзя.
Section 'D3 · Копия и поздняя запись' {
    $done = $false
    try {
        # Настройка копирует и сам файл: поздняя запись не должна положить в буфер старый вариант.
        [void](Ed-Copy 'd3c' @{ shots = @{ copyToClipboard = $true } }); Ed-Draw 0.3; Remove-Item $script:Files -Recurse -Force; [void](New-Item -ItemType File $script:Files); Keys '^s'
        Check 'D3: первый вариант не записан' (Ed-Says 'Снимок не сохранён*') (Ed-Status); Ed-Draw 0.6; [System.Windows.Forms.Clipboard]::Clear(); Keys '^c'
        Check 'D3: новый вариант скопирован' (Ed-Says 'Снимок скопирован*') (Ed-Status); $kept = Join-Path $env:TEMP 'sk-d3-clip-1.png'; $now = Join-Path $env:TEMP 'sk-d3-clip-2.png'; [System.Windows.Forms.Clipboard]::GetImage().Save($kept)
        Remove-Item $script:Files -Force; [void](New-Item -ItemType Directory $script:Files)
        $late = @(Ed-Files { Press-Id 'CardAction-folder-editor-0' })
        Check 'D3: скопированная правка не выдана за сохранённую в файл' ($late.Count -eq 1 -and (Ed-Says 'Сохранён прежний вариант*')) (Ed-Status)
        [System.Windows.Forms.Clipboard]::GetImage().Save($now); $n = Ed-Differ $kept $now; Check 'D3: поздняя запись не заменила новый вариант в буфере' ($n -eq 0) "отличается точек $n"
        Check 'D3: отданный в буфер вариант закрывается без вопроса' (Close-Shot); Stop-App; $done = $true
    } finally { St-Clean $done 'D3-копия' }
}

# То же без редактора: неудавшийся снимок ждёт папку в карточке, а в буфер тем временем положили другой.
Section 'D3 · Поздняя запись без редактора' {
    $done = $false
    try {
        [void](Ed-Copy 'd3w' @{ shots = @{ copyToClipboard = $true } }); Ed-Draw 0.3; Remove-Item $script:Files -Recurse -Force; [void](New-Item -ItemType File $script:Files)
        St-Monitor-Shot; Check 'D3: снимок без редактора ждёт папку' ((Card-Title 'folder-shot' 10) -like '*Снимок не сохранён') (Card-Title 'folder-shot' 1)
        Ed-Front; [System.Windows.Forms.Clipboard]::Clear(); Keys '^c'; Check 'D3: снимок из редактора скопирован' (Ed-Says 'Снимок скопирован*') (Ed-Status)
        $kept = [System.Windows.Forms.Clipboard]::GetImage().Size; Remove-Item $script:Files -Force; [void](New-Item -ItemType Directory $script:Files)
        $late = @(Ed-Files { Press-Id 'CardAction-folder-shot-0' }); $now = [System.Windows.Forms.Clipboard]::GetImage().Size
        Check 'D3: ждавший снимок записан' ($late.Count -eq 1) "новых $($late.Count)"
        Check 'D3: ждавший снимок не заменил новый в буфере' ($now -eq $kept) "в буфере $now, был $kept"
        Check 'D3: окно редактора закрывается без вопроса' (Close-Shot); Stop-App; $done = $true
    } finally { St-Clean $done 'D3-ждавший' }
}

# Вопрос у обоих редакторов общий, поэтому и клавиши в нём должны работать одинаково.
Section 'D3 · Вопрос в редакторе масок' {
    $done = $false
    try {
        St-Start 'd3m'; [void][Native]::SetCursorPos(5, 900); Pick-Scene; Draw-Mask; $window = @(St-Root 'MaskCanvas')[0]
        $window.GetCurrentPattern([System.Windows.Automation.WindowPattern]::Pattern).Close(); Check 'D3: редактор масок спрашивает о несохранённом' (Ed-Asks)
        Ed-Stay; $apply = ById 'MaskApply' 3; Check 'D3: участок остался после отказа' ($apply -and $apply.Current.IsEnabled); Press-Id 'MaskCancel'
        Check 'D3: «Отмена» закрывает редактор масок' ([bool](WaitFor { -not (ById 'MaskCanvas' 0.2) } 5)); Stop-App; $done = $true
    } finally { St-Clean $done 'D3-маски' }
}

Section 'D3 · Редактор во время записи' {
    $done = $false
    try {
        St-Start 'd3r' @{ shots = @{ reviewBeforeSave = $true } }; Pick-Scene; Press-Id 'Record'; [void](ById 'Stop' 10); Press-Id 'Draw'; Check 'D3: палитра открыта' ([bool](ById 'InkPen' 5))
        Ed-Review; Check 'D3: на время проверки палитра убрана' (-not (ById 'InkPen' 0.3)); $lost = St-Offscreen 'Stop'
        Check 'D3: «Стоп» доступен рядом с редактором' (-not $lost -and (ById 'Stop').Current.IsEnabled) $lost; Shot 'D3-во-время-записи'
        $new = Ed-Files { Press-Id 'ShotSave' }; Check 'D3: проверенный снимок сохранён, запись идёт, окно открыто' ($new.Count -eq 1 -and [bool](ById 'Pause' 2) -and [bool](ById 'ShotCanvas' 2)) "новых $($new.Count)"
        Check 'D3: до закрытия окна рисование не вернулось' (-not (ById 'InkPen' 0.3)); Check 'D3: окно закрылось без вопроса' (Close-Shot)
        Check 'D3: рисование вернулось после закрытия' ([bool](ById 'InkPen' 5)); Press-Id 'Pause'; [void](ById 'Resume' 5); Ed-Review; $new = Ed-Files { Press-Id 'ShotSave' }; $closed = Close-Shot
        Check 'D3: пауза после закрытия осталась паузой' ($new.Count -eq 1 -and $closed -and [bool](ById 'Resume' 3)) "новых $($new.Count), закрыт $closed"; Press-Id 'Resume'; Check 'D3: запись продолжена' ([bool](ById 'Pause' 5))
        Ed-Review; $video = St-Stop $script:Files; Check 'D3: «Стоп» при открытом редакторе сохраняет ролик' ([bool]$video); Check 'D3: редактор пережил остановку' ([bool](ById 'ShotCanvas' 2))
        $new = Ed-Files { Press-Id 'ShotSave' }; Check 'D3: снимок сохраняется после остановки' ($new.Count -eq 1) "новых $($new.Count)"; Check 'D3: и закрывается без вопроса' (Close-Shot); Stop-App; $done = $true
    } finally { St-Clean $done 'D3-запись' }
}
