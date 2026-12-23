# Сценарии A05, A06, A12–A15, завершение Windows и стабильность. Подключается из ui-acceptance.ps1.
# Один тон в виртуальном кабеле слышат и «динамик», и «микрофон»: два разных сигнала здесь не различаются.

# ---- Запуск и закрытие: каждая Section начинает и заканчивает без работающей программы ----
function Ses-Audio([bool]$speaker, [bool]$mic) { @{ speaker = $speaker; microphone = $mic; rememberMicrophone = $true; windowAudioNoticeShown = $true } }
function Ses-Start([string]$name, [hashtable]$more = @{}, [switch]$Keep) {
    Get-Process Shtrihkadr -ErrorAction SilentlyContinue | Stop-Process -Force; Start-Sleep -Milliseconds 300
    Start-App 'light' $true '' $more "-ses-$name" -Keep:$Keep
    if (-not (ById 'Record' 20)) { Check "Панель готова ($name)" $false; throw 'Программа не показала панель' }
}
function Ses-Guard([string]$sesTag, [scriptblock]$sesBody) {
    try { & $sesBody }
    catch { Shot "$sesTag-сбой"; Tree "$sesTag-сбой"; throw }
    finally {
        Stop-Tone
        # Во время записи --quit не действует и Stop-App завершает процесс: это уборка, а не падение программы.
        try { if ($script:App -and -not $script:App.HasExited) { Stop-App; $script:App = $null } } catch { Write-Host "Закрытие: $($_.Exception.Message)" }
        Get-Process Shtrihkadr -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
        Copy-Item "$($script:Data)\logs" "$out\журнал-$sesTag" -Recurse -Force -ErrorAction SilentlyContinue
    }
}

# ---- Ожидания без длинных пауз ----
function Ses-Wait([string]$id, [double]$sesSeconds = 10) {
    $condition = New-Object System.Windows.Automation.PropertyCondition $UIA::AutomationIdProperty, $id; $timer = [Diagnostics.Stopwatch]::StartNew()
    do { $found = Search $condition; if ($found) { return $found }; Start-Sleep -Milliseconds 15 } while ($timer.Elapsed.TotalSeconds -lt $sesSeconds)
}
function Ses-Text([string]$id) { $e = Ses-Wait $id 0; if ($e) { $e.Current.Name } else { '' } }
function Ses-At($clock, [double]$second) { while ($clock.Elapsed.TotalSeconds -lt $second) { Start-Sleep -Milliseconds 5 } }
function Ses-Hot([string]$keys) { [System.Windows.Forms.SendKeys]::SendWait($keys) }
# Момент по часам сценария, когда таймер панели перешёл на $value. Тик панели 100 мс: в среднем минус 0,05 с.
function Ses-Flip($clock, [string]$value) {
    $label = Ses-Wait 'Timer' 10; if (-not $label) { throw 'Нет таймера панели' }; $limit = $clock.Elapsed.TotalSeconds + 8
    while ($clock.Elapsed.TotalSeconds -lt $limit) {
        if ($label.Current.Name -eq $value) { return $clock.Elapsed.TotalSeconds - 0.05 }; Start-Sleep -Milliseconds 10
    }
    throw "Таймер не показал $value, сейчас «$($label.Current.Name)»"
}
# Когда на часах сценария началась запись. Годится любой переход таймера: первый можно и не застать.
function Ses-Zero($clock) {
    $label = Ses-Wait 'Timer' 10; if (-not $label) { throw 'Нет таймера панели' }; $first = $label.Current.Name; $limit = $clock.Elapsed.TotalSeconds + 5
    while ($clock.Elapsed.TotalSeconds -lt $limit) {
        $value = $label.Current.Name; $moment = $clock.Elapsed.TotalSeconds - 0.05
        if ($value -ne $first -and $value -match '^(\d+):(\d+)$') { return $moment - 60 * [int]$Matches[1] - [int]$Matches[2] }; Start-Sleep -Milliseconds 10
    }
    throw "Таймер стоит на «$first»"
}

# ---- Ролики. Только корень папки: фрагменты и временная сборка результатом не считаются ----
function Ses-Videos([string]$folder = $script:Files) { @(Get-ChildItem $folder -Filter *.mp4 -File -ErrorAction SilentlyContinue | Where-Object Name -notlike 'assembly-*') }
function Ses-NewVideo([string[]]$known, [string]$folder = $script:Files, [double]$seconds = 30) {
    $file = WaitFor { Ses-Videos $folder | Where-Object { $_.FullName -notin $known -and $_.Length -gt 0 } | Select-Object -First 1 } $seconds
    if (-not $file) { Check 'Появился готовый ролик' $false $folder; throw 'Нет нового ролика' }; $file
}
function Ses-Record {
    # Без задержки Press-Id: часы сценария должны стартовать вместе с записью, иначе отметки в ролике уезжают.
    if (-not (Use-Element (ById 'Record'))) { Check 'Кнопка Record нажимается' $false }
    if (-not (Ses-Wait 'Stop' 10)) { Check 'Запись началась' $false (Ses-Text 'CardTitle-error'); throw 'Запись не началась' }
    [Diagnostics.Stopwatch]::StartNew()
}
function Ses-Stop([string]$folder = $script:Files) {
    $known = @(Ses-Videos $folder | ForEach-Object FullName); Press-Id 'Stop'; Ses-NewVideo $known $folder; [void](ById 'Record' 30)
}

# ---- Звук: амплитуды тона по окнам 0,1 с. $to <= 0 отсчитывается от конца ----
function Ses-Levels($clip, [string]$hz, [double]$from = 0.3, [double]$to = -0.3) {
    $all = @($clip.tones.$hz); if ($to -le 0) { $to = $all.Count * 0.1 + $to }
    for ($i = [int][Math]::Ceiling($from * 10); $i -lt [Math]::Min($all.Count, [int][Math]::Floor($to * 10)); $i++) { [double]$all[$i] }
}
function Ses-Range($values) {
    if (-not @($values).Count) { return 'нет окон' }; $m = $values | Measure-Object -Minimum -Maximum
    '{0:n3}…{1:n3}, окон {2}' -f $m.Minimum, $m.Maximum, $m.Count
}
function Ses-Heard($values) { $v = @($values); $v.Count -ge 10 -and @($v | Where-Object { $_ -gt 0.02 }).Count -ge $v.Count * 0.9 }
function Ses-Quiet($values, [double]$limit = 0.005) { $v = @($values); $v.Count -ge 10 -and ($v | Measure-Object -Maximum).Maximum -lt $limit }

# ---- Панель и пиксели ----
function Ses-Channel([string]$id, [bool]$on) {
    $button = ById $id; if (($button.Current.Name -like '*Выключить*') -ne $on) { [void](Use-Element $button); Start-Sleep -Milliseconds 400 }
}
function Ses-Grab($rect) {
    $bitmap = New-Object System.Drawing.Bitmap ([int]$rect.Width), ([int]$rect.Height); $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    $graphics.CopyFromScreen([int]$rect.X, [int]$rect.Y, 0, 0, $bitmap.Size); $graphics.Dispose(); $bitmap
}
function Ses-Near($p, [int]$rgb, [int]$by = 14) {
    [Math]::Abs($p.R - (($rgb -shr 16) -band 255)) -le $by -and [Math]::Abs($p.G - (($rgb -shr 8) -band 255)) -le $by -and [Math]::Abs($p.B - ($rgb -band 255)) -le $by
}
# Шкала (элемента UI Automation у неё нет): сплошная полоса от 16 точек цветов светлой темы. Значок того же цвета такой не даёт.
# Возвращает число точек заполнения в строках шкалы.
function Ses-Meter([string]$id) {
    # Край кнопки не считается: рамка фокуса того же цвета, что и заполнение.
    $r = (ById $id).Current.BoundingRectangle; $r.Inflate(-4, -4); $bitmap = Ses-Grab $r; $count = 0
    for ($y = 0; $y -lt $bitmap.Height; $y++) {
        $run = 0; $best = 0; $filled = 0; $gap = 0
        for ($x = 0; $x -lt $bitmap.Width; $x++) {
            $p = $bitmap.GetPixel($x, $y); $fill = (Ses-Near $p 0x157362) -or (Ses-Near $p 0xBF383C)
            # Одна сглаженная точка на краю заполнения полосу не разрывает.
            if ($fill -or (Ses-Near $p 0xD7E3DF 6)) { $run++; $gap = 0; if ($fill) { $filled++ }; $best = [Math]::Max($best, $run) }
            elseif (++$gap -gt 1) { $run = 0 }
        }
        if ($best -ge 16) { $count += $filled }
    }
    $bitmap.Dispose(); $count
}
# Различающиеся точки в средней полосе двух снимков одного участка: там лежит штрих.
function Ses-Diff($a, $b) {
    $count = 0
    for ($y = [int]($a.Height * 0.4); $y -lt $a.Height * 0.6; $y++) {
        for ($x = 0; $x -lt $a.Width; $x += 6) { if ($a.GetPixel($x, $y).ToArgb() -ne $b.GetPixel($x, $y).ToArgb()) { $count++ } }
    }
    $count
}
function Ses-Mouse($element) {
    if (-not $element) { throw 'Нет элемента для щелчка' }; $r = $element.Current.BoundingRectangle
    [void][Native]::SetCursorPos($r.X + $r.Width / 2, $r.Y + $r.Height / 2); Start-Sleep -Milliseconds 100
    [Native]::Press(); Start-Sleep -Milliseconds 50; [Native]::Release(); Start-Sleep -Milliseconds 300
}
function Ses-Window($process, [string]$title) {
    $owner = New-Object System.Windows.Automation.PropertyCondition $UIA::ProcessIdProperty, $process.Id
    WaitFor { $UIA::RootElement.FindAll([System.Windows.Automation.TreeScope]::Children, $owner) | Where-Object { $_.Current.Name -like "$title*" } | Select-Object -First 1 } 10
}
# Во время паузы: чужое окно поверх сцены (сдвиг на клетку) и другой тон. Ни то ни другое не должно записаться.
function Ses-Intruder {
    $cover = Start-Cover 'Во время паузы' 430 160; Front-Window (Ses-Window $cover 'Во время паузы'); Start-Tone 880; $cover
}

Section 'A05 · Звук: четыре сочетания и выключение микрофона' { Ses-Guard 'A05' {
    # Громкость микрофона 0,35: складываясь в любой фазе, два пути одного тона не гасят друг друга.
    $audio = Ses-Audio $false $false; $audio.inputGain = 0.35; Ses-Start 'a05' @{ audio = $audio }; Pick-Scene; Start-Tone 440; $medians = @{}
    foreach ($case in @(@{ s = $false; m = $false; n = 'тишина' }, @{ s = $true; m = $false; n = 'динамик' },
                        @{ s = $false; m = $true; n = 'микрофон' }, @{ s = $true; m = $true; n = 'оба' })) {
        Ses-Channel 'Speaker' $case.s; Ses-Channel 'Microphone' $case.m; $clock = Ses-Record; Ses-At $clock 1.2
        $mic = Ses-Meter 'Microphone'; $speaker = Ses-Meter 'Speaker'
        Check "A05 $($case.n): шкалы только у включённых каналов" (($mic -ge 15) -eq $case.m -and ($speaker -ge 15) -eq $case.s) "точек шкалы: микрофон $mic, динамик $speaker"
        Shot "A05-$($case.n)"; Ses-At $clock 3; $clip = Probe (Ses-Stop).FullName '--tone', '440'; $levels = @(Ses-Levels $clip '440')
        $sorted = @($levels | Sort-Object); if ($sorted.Count) { $medians[$case.n] = $sorted[[int]($sorted.Count / 2)] }
        if ($case.s -or $case.m) { Check "A05 $($case.n): тон в ролике есть" (Ses-Heard $levels) "$(Ses-Range $levels)" }
        else { Check 'A05 оба выключены: тона нет' ($clip.frames -ge 30 -and ((-not $clip.audio) -or (Ses-Quiet $levels))) "дорожка $($clip.audio), $(Ses-Range $levels), кадров $($clip.frames)" }
    }
    Check 'A05: микрофон с громкостью 0,35 тише динамика' ($medians['микрофон'] -gt 0.02 -and $medians['микрофон'] -lt 0.7 * $medians['динамик']) (
        'медианы: динамик {0:n3}, микрофон {1:n3}, оба {2:n3}' -f $medians['динамик'], $medians['микрофон'], $medians['оба'])

    Ses-Channel 'Speaker' $false; Ses-Channel 'Microphone' $true; $clock = Ses-Record; $button = ById 'Microphone'; Ses-At $clock 3
    $off = $clock.Elapsed.TotalSeconds; [void](Use-Element $button); Ses-At $clock ($off + 1)
    Check 'A05: после выключения кнопка предлагает включить, шкалы нет' ((Ses-Text 'Microphone') -like 'Включить микрофон*' -and (Ses-Meter 'Microphone') -eq 0) (Ses-Text 'Microphone')
    Shot 'A05-выключен-посередине'; Ses-At $clock ($off + 3); $clip = Probe (Ses-Stop).FullName '--tone', '440'
    $before = @(Ses-Levels $clip '440' 0.3 ($off - 0.3)); $after = @(Ses-Levels $clip '440' ($off + 0.4) -0.2)
    Check 'A05: до выключения микрофона тон есть' (Ses-Heard $before) "выключен на $([Math]::Round($off, 2)) с; $(Ses-Range $before)"
    Check 'A05: после выключения тона нет, видео идёт дальше' ((Ses-Quiet $after) -and $clip.lastFrame -ge $off + 2.5) "$(Ses-Range $after); последний кадр $($clip.lastFrame) с"
} }

Section 'A06 · Пауза 10 + 20 + 10 и стоп на паузе' { Ses-Guard 'A06' {
    Ses-Start 'a06' @{ audio = (Ses-Audio $true $false) }; Press-Id 'Source'; Press-Id 'SourceTabScreen'
    [void](Use-Element (ById 'SourceMonitor1' 5)); Start-Sleep -Milliseconds 500; Keys '{ESC}'; Front-Window $sceneWindow
    [void][Native]::SetCursorPos(1900, 1000)
    # Середина второй клетки по кнопке сцены: кнопка стоит в (40, 440) рабочей области.
    $b = (Scene-Element 'Кнопка сцены').Current.BoundingRectangle; $cx = [int]($b.X - 40 + 315); $cy = [int]($b.Y - 440 + 160)
    $at = "$($cx - 30),$($cy - 40),60,80"; $look = '--tone', '440', '--tone', '880', '--area', "$at,4682B4", '--area', "$at,8FBC8F"; Start-Tone 440
    $known = @(Ses-Videos | ForEach-Object FullName); $clock = [Diagnostics.Stopwatch]::StartNew(); Ses-Hot '^%r'
    $zero = Ses-Zero $clock; Ses-At $clock ($zero + 10); Ses-Hot '^%p'; $first = $clock.Elapsed.TotalSeconds
    Check 'A06: пауза включилась' ([bool](Ses-Wait 'Resume' 5)); $frozen = Ses-Text 'PauseTimer'; $cover = Ses-Intruder
    try {
        $screen = Ses-Grab (New-Object System.Drawing.Rectangle $cx, $cy, 1, 1)
        Check 'A06: чужое окно на паузе действительно лежит поверх сцены' (Ses-Near $screen.GetPixel(0, 0) 0x4682B4) "$($screen.GetPixel(0, 0))"
        $screen.Dispose(); Shot 'A06-пауза'; Ses-At $clock ($first + 17)
    } finally { if (-not $cover.HasExited) { $cover.Kill() } }
    Start-Tone 440; Ses-At $clock ($first + 20)
    Check 'A06: таймер на паузе стоял 20 с' ((Ses-Text 'PauseTimer') -eq $frozen -and $frozen -in '00:09', '00:10') "было $frozen, стало $(Ses-Text 'PauseTimer')"
    Front-Window $sceneWindow; Ses-Hot '^%p'; $resumed = $clock.Elapsed.TotalSeconds
    # Если бы пауза вошла в отсчёт, таймер перескочил бы за 00:30 и не показал 00:11.
    $eleven = Ses-Flip $clock '00:11'; Ses-At $clock ($eleven + 9); Ses-Hot '^%s'; $end = $clock.Elapsed.TotalSeconds; $file = Ses-NewVideo $known
    [void](ById 'Record' 30); $clip = Probe $file.FullName ($look + @('--frame', "10.0,$($out.FullName)\A06-стык-паузы.png"))
    $wall = ($first - $zero) + ($end - $resumed)
    Check 'A06: 10 + 20 + 10 даёт ролик 20 ± 0,25 с' ([Math]::Abs($clip.duration - 20) -le 0.25) (
        'файл {0:n2} с; живое по часам {1:n2} с; всего прошло {2:n1} с; запуск записи занял {3:n2} с' -f $clip.duration, $wall, $end, $zero)
    Check 'A06: длительность сходится с живым временем по часам' ([Math]::Abs($clip.duration - $wall) -le 0.5) ('разница {0:n2} с' -f ($clip.duration - $wall))
    Check 'A06: чужого окна из паузы в ролике нет' ($clip.areas[0].match -eq 0 -and $clip.areas[1].miss -eq 0 -and $clip.areas[1].match -ge 550) (
        "кадров с чужим цветом $($clip.areas[0].match), со своим $($clip.areas[1].match), без своего $($clip.areas[1].miss)")
    $own = @(Ses-Levels $clip '440'); $alien = @(Ses-Levels $clip '880' 0 0)
    Check 'A06: звука из паузы в ролике нет' ((Ses-Heard $own) -and (Ses-Quiet $alien 0.03)) "440: $(Ses-Range $own); 880: $(Ses-Range $alien)"

    $known = @(Ses-Videos | ForEach-Object FullName); $clock = [Diagnostics.Stopwatch]::StartNew(); Ses-Hot '^%r'
    $zero = Ses-Zero $clock; Ses-At $clock ($zero + 5); Ses-Hot '^%p'
    Check 'A06: вторая пауза включилась' ([bool](Ses-Wait 'Resume' 5)); $cover = Ses-Intruder
    try { Start-Sleep 2; Ses-Hot '^%s'; $file = Ses-NewVideo $known } finally { if (-not $cover.HasExited) { $cover.Kill() } }
    $clip = Probe $file.FullName $look; $alien = @(Ses-Levels $clip '880' 0 0)
    Check 'A06: стоп на паузе сохраняет часть до паузы' ([Math]::Abs($clip.duration - 5) -le 0.25 -and $clip.areas[0].match -eq 0 -and $clip.areas[1].match -ge 130 -and (Ses-Quiet $alien 0.03)) (
        'файл {0:n2} с, чужих кадров {1}, 880: {2}' -f $clip.duration, $clip.areas[0].match, (Ses-Range $alien))
} }

Section 'A12 · Пропажа микрофона' { Ses-Guard 'A12-микрофон' {
    Ses-Start 'a12m' @{ audio = (Ses-Audio $false $true) }; Pick-Scene; Start-Tone 440; $disabled = @()
    try {
        $clock = Ses-Record; Ses-At $clock 3
        # Сначала только записывающая сторона кабеля; не вышло или программа не заметила — весь кабель.
        $devices = @(Get-PnpDevice -Class AudioEndpoint -PresentOnly | Where-Object { $_.FriendlyName -like 'CABLE Output*' -and $_.Status -eq 'OK' }) +
                   @(Get-PnpDevice -Class MEDIA -PresentOnly | Where-Object { $_.FriendlyName -like '*VB-Audio*' -and $_.Status -eq 'OK' })
        $title = ''; $how = @(); $begin = $clock.Elapsed.TotalSeconds
        foreach ($d in $devices) {
            try { Disable-PnpDevice -InstanceId $d.InstanceId -Confirm:$false; $disabled += $d.InstanceId; $how += $d.FriendlyName }
            catch { Write-Host "Не отключилось $($d.FriendlyName): $($_.Exception.Message)"; continue }
            $title = Card-Title 'microphone' 8
            if ($title) { break }
        }
        $lost = $clock.Elapsed.TotalSeconds; Check 'A12: микрофон отключён средствами Windows' ($disabled.Count -gt 0) ($how -join ', ')
        Check 'A12: карточка о пропаже микрофона' ($title -like '*Микрофон отключён') $title
        Check 'A12: в карточке есть замена и «без голоса»' ([bool](ByName 'Выбрать микрофон' 2) -and [bool](ByName 'Оставить без голоса' 2))
        Check 'A12: запись продолжается' ([bool](Ses-Wait 'Pause' 2)) "таймер $(Ses-Text 'Timer')"
        Check 'A12: на кнопке сказано, что микрофон не отвечает' ((Ses-Text 'Microphone') -like '*не отвечает*') (Ses-Text 'Microphone')
        Shot 'A12-микрофон-пропал'
    } finally {
        foreach ($id in $disabled) {
            Enable-PnpDevice -InstanceId $id -Confirm:$false -ErrorAction Continue
            Check 'A12: устройство звука включено обратно' ([bool](WaitFor { (Get-PnpDevice -InstanceId $id).Status -eq 'OK' } 20)) $id
        }
    }
    Start-Sleep 2; Start-Tone 440; Start-Sleep 2
    $inputs = @(Get-PnpDevice -Class AudioEndpoint -PresentOnly | Where-Object { $_.InstanceId -like '*{0.0.1.*' -and $_.Status -eq 'OK' })
    Check 'A12: вернувшийся микрофон сам не подключился' ((Ses-Text 'Microphone') -like '*не отвечает*') "$(Ses-Text 'Microphone'); устройств ввода $($inputs.Count): при одном переход на другой не проверен"
    $end = $clock.Elapsed.TotalSeconds; $clip = Probe (Ses-Stop).FullName '--tone', '440'; $before = @(Ses-Levels $clip '440' 0.3 ($begin - 0.3))
    $after = @(Ses-Levels $clip '440' ($lost + 0.3) -0.2); Check 'A12: до отключения тон с микрофона есть' (Ses-Heard $before) (Ses-Range $before)
    Check 'A12: после отключения и возврата устройства тона нет' (Ses-Quiet $after) (Ses-Range $after)
    Check 'A12: видео не прервалось' ($clip.duration -ge $end - 0.8 -and $clip.maxGap -lt 0.5) ('файл {0:n2} с, шло {1:n2} с, разрыв {2:n3} с' -f $clip.duration, $end, $clip.maxGap)
} }

Section 'A12 · Свёрнутое и закрытое окно' { Ses-Guard 'A12-окно' {
    Ses-Start 'a12w'; $other = Start-Cover 'Окно для закрытия'
    try {
        $window = Ses-Window $other 'Окно для закрытия'; Press-Id 'Source'; Press-Id 'SourceTabWindow'
        [void](Use-Element (WaitFor { Search-Like 'SourceWindow' '*Окно для закрытия*' } 10)); Start-Sleep -Milliseconds 500; Keys '{ESC}'
        Front-Window $window; $handle = [IntPtr]$window.Current.NativeWindowHandle; $clock = Ses-Record; Ses-At $clock 3
        $live = $clock.Elapsed.TotalSeconds; [Native]::Minimize($handle)
        Check 'A12: свёрнутое окно ставит запись на паузу' ([bool](WaitFor { (Ses-Text 'Attention') -eq 'Окно свёрнуто' } 5) -and -not (Ses-Wait 'Pause' 0)) (Ses-Text 'Attention')
        Shot 'A12-свёрнуто'; Start-Sleep 4; [Native]::Restore($handle)
        Check 'A12: после возврата окна показан кадр' ([bool](Ses-Wait 'FrameCheckImage' 8)); Start-Sleep 2
        Check 'A12: запись сама не продолжилась' (-not (Ses-Wait 'Pause' 0)) (Ses-Text 'Attention'); Press-Id 'AttentionAction'
        Check 'A12: продолжение по команде' ([bool](Ses-Wait 'Pause' 5)); $mark = $clock.Elapsed.TotalSeconds; Start-Sleep -Milliseconds 2500
        $known = @(Ses-Videos | ForEach-Object FullName); $live += $clock.Elapsed.TotalSeconds - $mark
        $window.GetCurrentPattern([System.Windows.Automation.WindowPattern]::Pattern).Close(); $file = Ses-NewVideo $known
        Check 'A12: о закрытии окна сказано' ((Ses-Wait 'CardText-saved' 5).Current.Name -like '*Окно закрылось*') (Ses-Text 'CardText-saved')
        Shot 'A12-окно-закрыто'
    } finally { if (-not $other.HasExited) { $other.Kill() } }
    $size = Probe $file.FullName; $ox = [int](($size.width - 1200) / 2); $oy = $size.height - 640 - $ox
    $clip = Probe $file.FullName '--area', "$($ox + 95),$($oy + 120),60,80,4682B4"
    Check 'A12: часть до закрытия сохранена и читается' ([Math]::Abs($clip.duration - $live) -le 0.8 -and $clip.areas[0].match -ge $clip.frames - 5 -and $clip.frames -ge 100) (
        'файл {0:n2} с, шла запись {1:n2} с, кадров {2}, с картинкой окна {3}' -f $clip.duration, $live, $clip.frames, $clip.areas[0].match)
} }

Section 'A13 · Блокировка и сон (имитация сообщениями)' { Ses-Guard 'A13' {
    Ses-Start 'a13' @{ audio = (Ses-Audio $true $false) }; Pick-Scene; Start-Tone 440; $clock = Ses-Record; Ses-At $clock 3
    $live = $clock.Elapsed.TotalSeconds; Send-Lock $true
    Check 'A13: блокировка ставит запись на паузу' ((Ses-Text 'Attention') -eq 'Windows заблокирована' -and -not (Ses-Wait 'Pause' 0)) (Ses-Text 'Attention')
    Start-Tone 880; Start-Sleep 2; Send-Lock $false; $shown = [bool](Ses-Wait 'FrameCheckImage' 8)
    Check 'A13: после разблокировки показан кадр для проверки' $shown; Start-Sleep 2
    Check 'A13: запись сама не продолжилась' ((Ses-Text 'Attention') -eq 'Запись ждала разблокировки' -and -not (Ses-Wait 'Pause' 0)) (Ses-Text 'Attention')
    Shot 'A13-после-разблокировки'
    # Сон при открытом предпросмотре: по таблице сбоев PRODUCT временные предпросмотры убираются.
    Send-Sleep $true; Start-Sleep 1; Check 'A13: на время сна предпросмотр кадра убран' ($shown -and -not (Ses-Wait 'FrameCheckClose' 0))
    Check 'A13: сон держит паузу' ((Ses-Text 'Attention') -eq 'Компьютер в режиме сна') (Ses-Text 'Attention'); Send-Sleep $false; Start-Sleep 1
    Check 'A13: после сна запись сама не продолжилась' ((Ses-Text 'Attention') -eq 'Компьютер вышел из сна' -and -not (Ses-Wait 'Pause' 0)) (Ses-Text 'Attention')
    Start-Tone 440; $button = Ses-Wait 'FrameCheckResume' 2; $mark = $clock.Elapsed.TotalSeconds
    if ($button) { [void](Use-Element $button) } else { Press-Id 'AttentionAction' }
    Check 'A13: продолжение по команде' ([bool](Ses-Wait 'Pause' 5)); Start-Sleep -Milliseconds 2500
    $live += $clock.Elapsed.TotalSeconds - $mark; Send-Sleep $true
    Check 'A13: сон во время записи ставит паузу' ((Ses-Text 'Attention') -eq 'Компьютер в режиме сна') (Ses-Text 'Attention')
    Start-Tone 880; Start-Sleep 2; Send-Sleep $false; Start-Sleep 1; Start-Tone 440; $mark = $clock.Elapsed.TotalSeconds; Press-Id 'AttentionAction'
    Start-Sleep 2; $live += $clock.Elapsed.TotalSeconds - $mark; $wall = $clock.Elapsed.TotalSeconds
    $clip = Probe (Ses-Stop).FullName '--tone', '440', '--tone', '880'
    Check 'A13: в ролике нет кадров за блокировку и сон' ([Math]::Abs($clip.duration - $live) -le 0.8 -and $clip.maxGap -lt 0.5) (
        'файл {0:n2} с, шла запись {1:n2} с, всего прошло {2:n1} с' -f $clip.duration, $live, $wall)
    $own = @(Ses-Levels $clip '440'); $alien = @(Ses-Levels $clip '880' 0 0)
    Check 'A13: звука из блокировки и сна в ролике нет' ((Ses-Heard $own) -and (Ses-Quiet $alien 0.03)) "440: $(Ses-Range $own); 880: $(Ses-Range $alien)"
} }

Section 'A13 · Блокировка во время «Проверяем…»' { Ses-Guard 'A13-проверка' {
    $verdict = 'не успели'
    for ($attempt = 1; $attempt -le 3 -and $verdict -in 'не успели', 'поздно'; $attempt++) {
        # Свежий процесс: кодировщик ещё не проверялся, и «Проверяем…» длится дольше.
        Ses-Start "a13p$attempt"; Pick-Scene; $button = ById 'Record'; [void](Use-Element $button); $timer = [Diagnostics.Stopwatch]::StartNew()
        do { $seen = $button.Current.Name -eq 'Проверяем…' } while (-not $seen -and $timer.Elapsed.TotalSeconds -lt 1.5); Send-Lock $true
        $title = Card-Title 'error' 6
        if ($title -like '*Запись не началась') { $verdict = 'отменена' }
        elseif ((Ses-Text 'Attention') -eq 'Windows заблокирована') { $verdict = 'поздно' }
        elseif ($seen -and (Ses-Wait 'Stop' 2)) { $verdict = 'идёт' }
    }
    Check 'A13: блокировка во время проверки не даёт записи начаться' ($verdict -eq 'отменена') "итог: $verdict, попыток $($attempt - 1)"
    if ($verdict -eq 'отменена') {
        Check 'A13: причина названа' ((Ses-Text 'CardText-error') -like '*Windows заблокировали*') (Ses-Text 'CardText-error'); Send-Lock $false
        Start-Sleep 2; Check 'A13: после разблокировки запись не началась сама' (-not (Ses-Wait 'Stop' 0) -and (Ses-Videos).Count -eq 0)
        Shot 'A13-запись-не-началась'
    }
} }

Section 'A13 · Редактор снимка при блокировке' { Ses-Guard 'A13-редактор' {
    Ses-Start 'a13e' @{ shots = @{ reviewBeforeSave = $true; idleAction = 'currentFrame' } }; Pick-Scene; Press-Id 'Camera'
    $canvas = ById 'ShotCanvas' 10; if (-not $canvas) { Check 'A13: редактор снимка открылся' $false; return }; Start-Sleep 1
    $r = $canvas.Current.BoundingRectangle; [void][Native]::SetCursorPos(5, 1000); $clean = Ses-Grab $r
    Drag ($r.X + $r.Width * 0.2) ($r.Y + $r.Height / 2) ($r.X + $r.Width * 0.8) ($r.Y + $r.Height / 2)
    [void][Native]::SetCursorPos(5, 1000); Start-Sleep -Milliseconds 500; $drawn = Ses-Grab $r; $stroke = Ses-Diff $clean $drawn
    Check 'A13: правка на снимке видна' ($stroke -ge 40) "изменённых точек $stroke"; Send-Lock $true; $hidden = Ses-Grab $r
    Check 'A13: редактор скрыт на время блокировки' (-not (Ses-Wait 'ShotCanvas' 0) -and (Ses-Diff $drawn $hidden) -gt 500) "отличается точек $(Ses-Diff $drawn $hidden)"
    Shot 'A13-редактор-скрыт'; Send-Lock $false; Check 'A13: редактор вернулся' ([bool](Ses-Wait 'ShotCanvas' 5)); Start-Sleep 1; $back = Ses-Grab $r
    $delta = Ses-Diff $drawn $back; Check 'A13: несохранённая правка на месте' ($delta -le 20) "отличается точек $delta из $stroke штриха"
    Shot 'A13-редактор-вернулся'; $clean.Dispose(); $drawn.Dispose(); $hidden.Dispose(); $back.Dispose(); Press-Id 'ShotSave'
    $picture = WaitFor { Newest-Picture } 10; $painted = $false
    if ($picture) {
        # Штрих идёт по середине кадра, где у сцены только белый фон.
        $bitmap = New-Object System.Drawing.Bitmap $picture.FullName
        foreach ($dy in -8..8) { if (-not (Ses-Near $bitmap.GetPixel([int]($bitmap.Width / 2), [int]($bitmap.Height / 2) + $dy) 0xFFFFFF)) { $painted = $true } }
        $bitmap.Dispose()
    }
    Check 'A13: правка попала в сохранённый PNG' $painted
} }

Section 'A14 · Нехватка места и другая папка' { Ses-Guard 'A14' {
    $letter = 'T', 'U', 'V', 'W', 'X' | Where-Object { -not (Test-Path "${_}:\") } | Select-Object -First 1; $vhd = Join-Path $env:TEMP 'sk-a14.vhd'
    $commands = Join-Path $env:TEMP 'sk-a14-diskpart.txt'
    try {
        Remove-Item $vhd -Force -ErrorAction SilentlyContinue
        [IO.File]::WriteAllLines($commands, [string[]]@("create vdisk file=`"$vhd`" maximum=600 type=expandable", "select vdisk file=`"$vhd`"", 'attach vdisk',
                'create partition primary', 'format fs=ntfs quick label=SKA14', "assign letter=$letter"), [Text.Encoding]::ASCII)
        $text = & diskpart.exe /s $commands; if (-not (WaitFor { Test-Path "${letter}:\" } 20)) { throw "Том не создан: $($text -join ' ')" }
        $root = "${letter}:\sk"; New-Item -ItemType Directory -Force $root | Out-Null
        Ses-Start 'a14' @{ folders = @{ mode = 'shared'; shared = $root; cloudNoticeShown = $true } }; Pick-Scene
        $clock = Ses-Record; Ses-At $clock 2; $old = Ses-Stop $root; $oldHash = (Get-FileHash $old.FullName).Hash
        [void](Use-Element (ById 'CardClose-saved' 5)); $clock = Ses-Record; Ses-At $clock 12; $drive = New-Object IO.DriveInfo $letter
        & fsutil.exe file createnew "${letter}:\fill1.bin" ($drive.AvailableFreeSpace - 340MB) | Out-Null; $low = Card-Title 'disk' 8
        Check 'A14: предупреждение о малом месте' ($low -like '*На диске мало места') "$low $(Ses-Text 'CardText-disk')"; Shot 'A14-мало-места'
        & fsutil.exe file createnew "${letter}:\fill2.bin" ($drive.AvailableFreeSpace - 1MB) | Out-Null; $title = Card-Title 'error' 30
        Check 'A14: кончилось место — честное сообщение' ($title -like '*Не удалось собрать ролик' -and (Ses-Text 'CardText-error') -like '*Фрагменты сохранены*места*') "$title / $(Ses-Text 'CardText-error')"
        Shot 'A14-не-собрано'
        Check 'A14: сообщения об успехе и нового файла нет' (-not (Ses-Wait 'CardTitle-saved' 1) -and (Ses-Videos $root).Count -eq 1) "файлов $((Ses-Videos $root).Count)"
        $session = Get-ChildItem "$root\Незавершённые записи" -Directory | Select-Object -First 1
        $manifest = Get-Content "$($session.FullName)\session.json" -Raw -Encoding UTF8 | ConvertFrom-Json; $parts = @($manifest.segments)
        $closed = 0.0; foreach ($part in $parts) { $closed += (Probe "$($session.FullName)\$($part.file)").duration }
        Check 'A14: закрытые фрагменты целы и читаются' ($parts.Count -ge 2 -and $closed -ge 9) ('фрагментов {0}, {1:n2} с' -f $parts.Count, $closed)

        $other = (New-Item -ItemType Directory -Force (Join-Path $script:Data 'other')).FullName; $same = Join-Path $other $manifest.outputName
        [IO.File]::WriteAllText($same, 'прежний файл с тем же именем'); $sameHash = (Get-FileHash $same).Hash
        $known = @(Ses-Videos $other | ForEach-Object FullName)
        # Щелчок мышью: выбор папки открывается в потоке окна, и вызов через UI Automation ждал бы его закрытия.
        Ses-Mouse (Ses-Wait 'CardAction-error-1' 5); $edit = ById '1152' 10; Check 'A14: открылся выбор папки' ([bool]$edit)
        # Поле системного диалога не даёт задать текст через UI Automation: путь вставляется, как это сделал бы человек.
        [System.Windows.Forms.Clipboard]::SetText($other); Ses-Mouse $edit; Keys '^a'; Keys '^v'; Shot 'A14-выбор-папки'
        # У строк списка в диалоге идентификаторы тоже числа, поэтому «1» ищется вместе с подписью кнопки.
        $ok = New-Object System.Windows.Automation.AndCondition (New-Object System.Windows.Automation.PropertyCondition $UIA::AutomationIdProperty, '1'),
            (New-Object System.Windows.Automation.PropertyCondition $UIA::NameProperty, 'Выбрать')
        for ($i = 0; $i -lt 3 -and (ById '1152' 1); $i++) { Ses-Mouse (WaitFor { Search $ok } 2); Start-Sleep 1 }
        $file = Ses-NewVideo $known $other 40
        $clip = Probe $file.FullName
        Check 'A14: в другой папке готовый ролик из сохранённых фрагментов' ($clip.duration -ge $closed - 0.2 -and $clip.frames -ge 250) ('{0}: {1:n2} с, закрыто было {2:n2} с' -f $file.Name, $clip.duration, $closed)
        Check 'A14: одноимённый файл не перезаписан' ((Get-FileHash $same).Hash -eq $sameHash -and $file.BaseName -like '* (2)') $file.Name
        Check 'A14: прежний ролик не тронут' ((Get-FileHash $old.FullName).Hash -eq $oldHash); Shot 'A14-другая-папка'
    }
    catch { Shot 'A14-до-уборки'; Tree 'A14-до-уборки'; throw }
    finally {
        if ($script:App -and -not $script:App.HasExited) { $script:App.Kill(); [void]$script:App.WaitForExit(5000); $script:App = $null }
        [IO.File]::WriteAllLines($commands, [string[]]@("select vdisk file=`"$vhd`"", 'detach vdisk'), [Text.Encoding]::ASCII)
        & diskpart.exe /s $commands | Out-Null; Remove-Item $vhd, $commands -Force -ErrorAction SilentlyContinue
    }
} }

Section 'A15 · Сбой процесса и восстановление' { Ses-Guard 'A15' {
    $more = @{ audio = (Ses-Audio $true $false) }; Ses-Start 'a15' $more; Pick-Scene; Start-Tone 440; $clock = Ses-Record; Ses-At $clock 14.5
    $script:App.Kill(); $ran = $clock.Elapsed.TotalSeconds; [void]$script:App.WaitForExit(5000); $script:App = $null; Stop-Tone
    $session = Get-ChildItem (Join-Path $script:Files 'Незавершённые записи') -Directory | Select-Object -First 1
    $manifest = Get-Content "$($session.FullName)\session.json" -Raw -Encoding UTF8 | ConvertFrom-Json; $closed = 0.0
    foreach ($part in @($manifest.segments)) { $closed += $part.frameCount / $manifest.fps }
    Check 'A15: до сбоя закрыто не меньше двух фрагментов' (@($manifest.segments).Count -ge 2) ('{0} шт., {1:n2} с из {2:n2} с' -f @($manifest.segments).Count, $closed, $ran)
    Ses-Start 'a15' $more -Keep; Check 'A15: предложено восстановление' ((Card-Title 'recovery' 15) -like '*незавершённая запись')
    Shot 'A15-восстановление'; $known = @(Ses-Videos | ForEach-Object FullName); Press-Id 'CardAction-recovery-0'
    $file = Ses-NewVideo $known $script:Files 60; $clip = Probe $file.FullName '--tone', '440'
    Check 'A15: ролик не короче закрытых фрагментов' ($clip.duration -ge $closed - 0.15 -and $clip.duration -le $ran + 0.3) ('файл {0:n2} с, закрыто {1:n2} с' -f $clip.duration, $closed)
    $levels = @(Ses-Levels $clip '440'); $sorted = @($levels | Sort-Object)
    $floor = $(if ($sorted.Count) { 0.5 * $sorted[[int]($sorted.Count / 2)] } else { 0 }); $holes = @($levels | Where-Object { $_ -lt $floor }).Count
    Check 'A15: звук на стыках без провалов' ($levels.Count -ge 90 -and $floor -gt 0.01 -and $holes -eq 0) "$(Ses-Range $levels), провалов $holes"
    Check 'A15: кадры на стыках без разрывов' ($clip.maxGap -lt 0.2 -and $clip.lastFrame -ge $clip.duration - 0.2 -and $clip.frames -ge 200) "maxGap $($clip.maxGap) с, кадров $($clip.frames)"
    Check 'A15: о потерянном хвосте сказано' ((Ses-Text 'CardText-saved') -like '*восстановить не удалось*') (Ses-Text 'CardText-saved')
} }

Section 'Завершение Windows (имитация сообщениями)' { Ses-Guard 'завершение' {
    # Спросить о завершении (WM_QUERYENDSESSION) и сразу отменить его (WM_ENDSESSION, 0).
    function Ses-Ask { Send-Host 0x11; [void](Send-Host 0x16 0) }
    $more = @{ shots = @{ reviewBeforeSave = $true; idleAction = 'currentFrame' } }; Ses-Start 'end' $more; Pick-Scene; $answer = Ses-Ask
    Check 'Завершение: в ожидании без снимка не держит' ($answer -eq 1) "ответ $answer"; $clock = Ses-Record; Ses-At $clock 1.5; $answer = Ses-Ask
    Check 'Завершение: запись без снимка не держит' ($answer -eq 1) "ответ $answer"; Press-Id 'Camera'
    Check 'Завершение: снимок ждёт проверки' ((Card-Title 'review') -like '*Проверьте снимок'); $answer = Ses-Ask
    Check 'Завершение: при записи и ожидающем снимке держит' ($answer -eq 0) "ответ $answer"; Shot 'завершение-ждёт-снимок'
    Press-Id 'CardAction-review-1'; $answer = Ses-Ask
    Check 'Завершение: после удаления снимка не держит' ($answer -eq 1 -and [bool](Ses-Wait 'Pause' 2)) "ответ $answer"; Ses-At $clock 6
    $known = @(Ses-Videos | ForEach-Object FullName); $ran = $clock.Elapsed.TotalSeconds; $answer = Send-Host 0x16 1
    # Windows после ответа вправе убить процесс: всё нужное должно быть уже на диске.
    if (-not $script:App.HasExited) { $script:App.Kill() }; [void]$script:App.WaitForExit(5000); $script:App = $null
    Check 'Завершение: программа ответила на WM_ENDSESSION' ($answer -eq 0) "ответ $answer (-1 значит не уложилась в 10 с)"
    $file = Ses-Videos | Where-Object { $_.FullName -notin $known } | Select-Object -First 1; $how = 'ролик дописан сразу'
    if (-not $file) {
        $how = 'ролик восстановлен после перезапуска'; Ses-Start 'end' $more -Keep
        Check 'Завершение: запись предложена к восстановлению' ((Card-Title 'recovery' 15) -like '*незавершённая запись')
        Press-Id 'CardAction-recovery-0'; $file = Ses-NewVideo $known
    }
    $clip = Probe $file.FullName
    Check 'Завершение: запись не потеряна' ($clip.duration -ge $ran - 0.8 -and $clip.frames -ge 100) ('{0}; файл {1:n2} с из {2:n2} с' -f $how, $clip.duration, $ran)
    if ($how -eq 'ролик дописан сразу') {
        $history = Get-Content "$($script:Data)\history.json" -Raw -Encoding UTF8 -ErrorAction SilentlyContinue | ConvertFrom-Json
        Check 'Завершение: ролик есть в «Последних файлах»' (@($history.items | Where-Object { $_.path -like "*$($file.Name)" }).Count -eq 1)
    }
} }

Section 'Стабильность: 25 циклов записи' { Ses-Guard 'циклы' {
    Ses-Start 'cycles'; Pick-Scene; $handles = @(); $timer = [Diagnostics.Stopwatch]::StartNew()
    for ($i = 1; $i -le 25 -and $timer.Elapsed.TotalSeconds -lt 150; $i++) {
        Ses-Hot '^%r'; if (-not (Ses-Wait 'Stop' 10)) { break }; Start-Sleep -Milliseconds 400
        Ses-Hot '^%p'; if (-not (Ses-Wait 'Resume' 5)) { break }; Ses-Hot '^%p'; if (-not (Ses-Wait 'Pause' 5)) { break }
        Start-Sleep -Milliseconds 400; Ses-Hot '^%s'; if (-not (Ses-Wait 'Record' 20)) { break }; $script:App.Refresh()
        $handles += $script:App.HandleCount; $memory = [int]($script:App.PrivateMemorySize64 / 1MB)
        if ($i -eq 5) { $types = [HandleTypes]::Count($script:App.Handle); $memoryBefore = $memory }
    }
    Check 'Стабильность: 25 циклов Старт → Пауза → Продолжить → Стоп' ($handles.Count -eq 25) ('пройдено {0} за {1:n0} с' -f $handles.Count, $timer.Elapsed.TotalSeconds)
    if ($handles.Count -eq 25) {
        $middle = @($handles[10..14] | Sort-Object)[2]; $last = @($handles[20..24] | Sort-Object)[2]
        # Десять циклов между серединами: рост на один дескриптор за запись уже утечка.
        Check 'Стабильность: дескрипторы не растут устойчиво' ($last - $middle -lt 10) (
            "медиана циклов 11–15: $middle, 21–25: $last; после пятого цикла: $([HandleTypes]::Growth($types, [HandleTypes]::Count($script:App.Handle))); ряд: $($handles -join ' ')")
        Check 'Стабильность: память не растёт устойчиво' ($memory - $memoryBefore -le 60) "после пятого цикла $memoryBefore МБ, после последнего $memory МБ"
    }
    $files = Ses-Videos; $bad = @()
    foreach ($file in $files) {
        try { if ((Probe $file.FullName).frames -lt 10) { $bad += "$($file.Name): мало кадров" } } catch { $bad += "$($file.Name): $($_.Exception.Message)" }
    }
    $left = @(Get-ChildItem $script:Files -Recurse -File).Count - $files.Count
    Check 'Стабильность: все ролики читаются, хвостов нет' ($files.Count -eq $handles.Count -and $files.Count -gt 0 -and $bad.Count -eq 0 -and $left -eq 0) "роликов $($files.Count), лишних файлов $left $($bad -join '; ')"
} }
