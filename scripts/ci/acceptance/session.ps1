# Сценарии A05, A06, A12–A15, завершение Windows и стабильность. Подключается из ui-acceptance.ps1.
# Один тон в виртуальном кабеле слышат и «динамик», и «микрофон»: два разных сигнала здесь не различаются.
. "$PSScriptRoot\session-lib.ps1"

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
    $zero = Ses-Zero $clock; Ses-At $clock ($zero + 10); Ses-Hot '^%p'
    Check 'A06: вторая пауза включилась' ([bool](Ses-Wait 'Resume' 5)); $cover = Ses-Intruder
    try { Start-Sleep 20; Ses-Hot '^%s'; $file = Ses-NewVideo $known } finally { if (-not $cover.HasExited) { $cover.Kill() } }
    $clip = Probe $file.FullName $look; $alien = @(Ses-Levels $clip '880' 0 0)
    Check 'A06: стоп на паузе сохраняет часть до паузы' ([Math]::Abs($clip.duration - 10) -le 0.25 -and $clip.areas[0].match -eq 0 -and $clip.areas[1].match -ge 280 -and (Ses-Quiet $alien 0.03)) (
        'файл {0:n2} с, чужих кадров {1}, 880: {2}' -f $clip.duration, $clip.areas[0].match, (Ses-Range $alien))
} }

Section 'A12 · Пропажа микрофона' { Ses-Guard 'A12-микрофон' {
    Ses-Start 'a12m' @{ audio = (Ses-Audio $false $true) }; Pick-Scene; Start-Tone 440; $disabled = @()
    try {
        $clock = Ses-Record; Ses-At $clock 3
        # То же, что «Отключить» в параметрах звука. Через диспетчер устройств открытый поток не прерывается.
        $device = Get-PnpDevice -Class AudioEndpoint -PresentOnly | Where-Object { $_.FriendlyName -like 'CABLE Output*' -and $_.Status -eq 'OK' } | Select-Object -First 1
        $id = ($device.InstanceId -replace '^SWD\\MMDEVAPI\\', '').ToLowerInvariant(); $begin = $clock.Elapsed.TotalSeconds
        $code = [AudioEndpointSwitch]::Show($id, $false); if ($code -eq 0) { $disabled += $id }
        $title = Card-Title 'microphone' 8
        $lost = $clock.Elapsed.TotalSeconds; Check 'A12: микрофон отключён средствами Windows' ($code -eq 0) ('{0}, код {1:X8}' -f $device.FriendlyName, $code)
        Check 'A12: карточка о пропаже микрофона' ($title -like '*Микрофон отключён') $title
        Check 'A12: в карточке есть замена и «без голоса»' ([bool](ByName 'Выбрать микрофон' 2) -and [bool](ByName 'Оставить без голоса' 2))
        Check 'A12: запись продолжается' ([bool](Ses-Wait 'Pause' 2)) "таймер $(Ses-Text 'Timer')"
        Check 'A12: на кнопке сказано, что микрофон не отвечает' ((Ses-Text 'Microphone') -like '*не отвечает*') (Ses-Text 'Microphone')
        Shot 'A12-микрофон-пропал'
    } finally {
        foreach ($id in $disabled) {
            Check 'A12: устройство звука включено обратно' ([AudioEndpointSwitch]::Show($id, $true) -eq 0) $id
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
    Ses-Start 'a12w' @{ audio = (Ses-Audio $false $true) }; $other = Start-Cover 'Окно для закрытия'; $id = $null
    try {
        $window = Ses-Window $other 'Окно для закрытия'; Press-Id 'Source'; Press-Id 'SourceTabWindow'
        [void](Use-Element (WaitFor { Search-Like 'SourceWindow' '*Окно для закрытия*' } 10)); Start-Sleep -Milliseconds 500; Keys '{ESC}'
        Front-Window $window; $handle = [IntPtr]$window.Current.NativeWindowHandle; $clock = Ses-Record; Ses-At $clock 3
        $device = Get-PnpDevice -Class AudioEndpoint -PresentOnly | Where-Object { $_.FriendlyName -like 'CABLE Output*' -and $_.Status -eq 'OK' } | Select-Object -First 1
        $id = ($device.InstanceId -replace '^SWD\\MMDEVAPI\\', '').ToLowerInvariant()
        Check 'A12 подряд: микрофон отключён' ($id -and [AudioEndpointSwitch]::Show($id, $false) -eq 0) $device.FriendlyName
        Check 'A12 подряд: карточка о пропаже микрофона' ((Card-Title 'microphone' 8) -like '*Микрофон отключён')
        Start-Sleep 2; Check 'A12 подряд: запись продолжается' ([bool](Ses-Wait 'Pause' 2)) "таймер $(Ses-Text 'Timer')"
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
    } finally {
        if ($id) { Check 'A12 подряд: устройство звука включено обратно' ([AudioEndpointSwitch]::Show($id, $true) -eq 0) $id }
        if (-not $other.HasExited) { $other.Kill() }
    }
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
    try {
        $letter = Ses-Disk
        $root = "${letter}:\sk"; New-Item -ItemType Directory -Force $root | Out-Null
        Ses-Start 'a14' @{ folders = @{ mode = 'shared'; shared = $root; cloudNoticeShown = $true } }; Pick-Scene
        $clock = Ses-Record; Ses-At $clock 2; $old = Ses-Stop $root; $oldHash = (Get-FileHash $old.FullName).Hash
        [void](Use-Element (ById 'CardClose-saved' 5)); $clock = Ses-Record; Ses-At $clock 12
        Ses-Fill $letter 340MB; $low = Card-Title 'disk' 8
        Check 'A14: предупреждение о малом месте' ($low -like '*На диске мало места') "$low $(Ses-Text 'CardText-disk')"; Shot 'A14-мало-места'
        Ses-Fill $letter 1MB; $title = Card-Title 'error' 30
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
    finally { Ses-DiskOff }
} }

Section 'A15 · Сбой процесса и восстановление' { Ses-Guard 'A15' {
    $more = @{ audio = (Ses-Audio $true $false) }; Ses-Start 'a15' $more; Pick-Scene; Start-Tone 440; $clock = Ses-Record; Ses-At $clock 62
    $script:App.Kill(); $ran = $clock.Elapsed.TotalSeconds; [void]$script:App.WaitForExit(5000); $script:App = $null; Stop-Tone
    $session = Get-ChildItem (Join-Path $script:Files 'Незавершённые записи') -Directory | Select-Object -First 1
    $manifest = Get-Content "$($session.FullName)\session.json" -Raw -Encoding UTF8 | ConvertFrom-Json; $closed = 0.0
    foreach ($part in @($manifest.segments)) { $closed += $part.frameCount / $manifest.fps }
    Check 'A15: до сбоя закрыто не меньше двух фрагментов' (@($manifest.segments).Count -ge 2) ('{0} шт., {1:n2} с из {2:n2} с' -f @($manifest.segments).Count, $closed, $ran)
    Ses-Start 'a15' $more -Keep; Check 'A15: предложено восстановление' ((Card-Title 'recovery' 15) -like '*незавершённая запись')
    Shot 'A15-восстановление'; $known = @(Ses-Videos | ForEach-Object FullName); Press-Id 'CardAction-recovery-0'
    $file = Ses-NewVideo $known $script:Files 60; $clip = Probe $file.FullName '--tone', '440', '--seek', '8.5', '--seek', '2.5', '--seek', '5.5'
    Check 'A15: ролик не короче закрытых фрагментов' ($clip.duration -ge $closed - 0.15 -and $clip.duration -le $ran + 0.3) ('файл {0:n2} с, закрыто {1:n2} с' -f $clip.duration, $closed)
    $levels = @(Ses-Levels $clip '440'); $sorted = @($levels | Sort-Object)
    $floor = $(if ($sorted.Count) { 0.5 * $sorted[[int]($sorted.Count / 2)] } else { 0 }); $holes = @($levels | Where-Object { $_ -lt $floor }).Count
    Check 'A15: звук на стыках без провалов' ($levels.Count -ge 90 -and $floor -gt 0.01 -and $holes -eq 0) "$(Ses-Range $levels), провалов $holes"
    Check 'A15: кадры на стыках без разрывов' ($clip.maxGap -lt 0.2 -and $clip.lastFrame -ge $clip.duration - 0.2 -and $clip.frames -ge 200) "maxGap $($clip.maxGap) с, кадров $($clip.frames)"
    Check 'A15: о потерянном хвосте сказано' ((Ses-Text 'CardText-saved') -like '*восстановить не удалось*') (Ses-Text 'CardText-saved')
    $same = @($clip.seeks | Where-Object { $_.same }).Count
    Check 'A15: перемотка через стыки даёт тот же кадр, что и проход подряд' ($same -eq 3) "совпало $same из 3"
    Add-Type -AssemblyName PresentationCore; $player = $null
    try {
        try { $player = New-Object System.Windows.Media.MediaPlayer; $player.Open([Uri]$file.FullName); Ses-Pump 3 }
        catch { Write-Host "Проигрыватель: $($_.Exception.Message)" }
        if (-not $player -or -not $player.NaturalDuration.HasTimeSpan) { Unchecked 'A15: воспроизведение через стык' 'проигрыватель Windows не открыл файл' }
        else {
            $player.Position = [TimeSpan]::FromSeconds(3.5); $player.Play(); Ses-Pump 4
            Check 'A15: позиция проигрывателя Windows проходит через стык' ($player.Position.TotalSeconds -ge 6.5) "позиция $($player.Position)"
        }
    } finally { if ($player) { $player.Close() } }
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

Section 'Стабильность: 50 циклов записи' { Ses-Guard 'циклы' {
    # Громкость микрофона 0,35: два пути одного тона не гасят друг друга (как в A05).
    $audio = Ses-Audio $true $true; $audio.inputGain = 0.35; Ses-Start 'cycles' @{ audio = $audio }; Pick-Scene; $handles = @(); $timer = [Diagnostics.Stopwatch]::StartNew()
    for ($i = 1; $i -le 50 -and $timer.Elapsed.TotalSeconds -lt 300; $i++) {
        Ses-Hot '^%r'; if (-not (Ses-Wait 'Stop' 10)) { break }; Start-Sleep -Milliseconds 400
        Ses-Hot '^%p'; if (-not (Ses-Wait 'Resume' 5)) { break }; Ses-Hot '^%p'; if (-not (Ses-Wait 'Pause' 5)) { break }
        Start-Sleep -Milliseconds 400; Ses-Hot '^%s'; if (-not (Ses-Wait 'Record' 20)) { break }; $script:App.Refresh()
        $handles += $script:App.HandleCount; $memory = [int]($script:App.PrivateMemorySize64 / 1MB)
        if ($i -eq 5) { $types = [HandleTypes]::Count($script:App.Handle); $memoryBefore = $memory }
    }
    Check 'Стабильность: 50 циклов Старт → Пауза → Продолжить → Стоп' ($handles.Count -eq 50) ('пройдено {0} за {1:n0} с' -f $handles.Count, $timer.Elapsed.TotalSeconds)
    if ($handles.Count -eq 50) {
        # Середины пятёрок через каждые 10 циклов и типичный прирост между ними. Утечка растёт на каждом отрезке,
        # а разовое выделение памяти системой даёт одну ступеньку. Порог — полдескриптора за запись.
        $levels = @(5, 15, 25, 35, 45 | ForEach-Object { @($handles[$_..($_ + 4)] | Sort-Object)[2] })
        $steps = @(1..4 | ForEach-Object { $levels[$_] - $levels[$_ - 1] } | Sort-Object); $pace = ($steps[1] + $steps[2]) / 2
        Check 'Стабильность: дескрипторы не растут устойчиво' ($pace -lt 5 -and $levels[4] - $levels[0] -lt 40) (
            "уровни через 10 циклов: $($levels -join ' → '), типичный прирост $pace; после пятого цикла: $([HandleTypes]::Growth($types, [HandleTypes]::Count($script:App.Handle))); ряд: $($handles -join ' ')")
        Check 'Стабильность: память не растёт устойчиво' ($memory - $memoryBefore -le 60) "после пятого цикла $memoryBefore МБ, после последнего $memory МБ"
    }
    $files = Ses-Videos; $bad = @()
    foreach ($file in $files) {
        try { if ((Probe $file.FullName).frames -lt 10) { $bad += "$($file.Name): мало кадров" } } catch { $bad += "$($file.Name): $($_.Exception.Message)" }
    }
    $left = @(Get-ChildItem $script:Files -Recurse -File).Count - $files.Count
    Check 'Стабильность: все ролики читаются, хвостов нет' ($files.Count -eq $handles.Count -and $files.Count -gt 0 -and $bad.Count -eq 0 -and $left -eq 0) "роликов $($files.Count), лишних файлов $left $($bad -join '; ')"
    Start-Sleep 2; $videos = Ses-Videos
    $locked = @($videos | Where-Object { try { [IO.File]::Open($_.FullName, 'Open', 'ReadWrite', 'None').Dispose(); $false } catch { $true } })
    Check 'Стабильность: незакрытых файлов нет' ($videos.Count -gt 0 -and $locked.Count -eq 0) "роликов $($videos.Count), занято $($locked.Count) $($locked.Name -join ', ')"
    Start-Tone 440; $clock = Ses-Record; Ses-At $clock 1.5; $mic = Ses-Meter 'Microphone'; $speaker = Ses-Meter 'Speaker'
    Check 'Стабильность: после циклов оба устройства отдают сигнал' ($mic -ge 15 -and $speaker -ge 15) "точек шкалы: микрофон $mic, динамик $speaker"
    Ses-At $clock 3; $clip = Probe (Ses-Stop).FullName '--tone', '440'; $levels = @(Ses-Levels $clip '440')
    Check 'Стабильность: после циклов звук по-прежнему пишется' (Ses-Heard $levels) (Ses-Range $levels)
} }

# WinUI оставляет Windows по паре объектов с каждого нового окна-всплывашки: меню и подсказка обязаны служить повторно.
Section 'Стабильность: меню и подсказки' { Ses-Guard 'меню' {
    Ses-Start 'menus' @{ audio = (Ses-Audio $false $false) }; Pick-Scene; $camera = ById 'Camera' 5; $box = $camera.Current.BoundingRectangle
    $away = { [Native]::Hover(5, 900); Start-Sleep -Milliseconds 500 }; $title = $camera.Current.Name
    # Подсказка именно этой кнопки: у кнопки с фокусом бывает своя.
    $hover = { [Native]::Hover($box.X + 14, $box.Y + 14); WaitFor { $shown = ById 'Tip' 0; if ($shown -and $shown.Current.Name.StartsWith($title)) { $shown } } 4 }
    & $away; $tip = & $hover; $text = $(if ($tip) { $tip.Current.Name }); $at = $(if ($tip) { $tip.Current.BoundingRectangle }); Shot 'подсказка'
    Check 'Подсказка при наведении называет действие' ([bool]$text) "«$text», кнопка «$title»"
    Check 'Подсказка не закрывает свою кнопку' ($at -and -not $at.IntersectsWith($box)) "подсказка $at, кнопка $box"
    & $away; Check 'Подсказка исчезает, когда указатель ушёл' (-not (ById 'Tip' 0.3))
    [void](& $hover); Ses-Hot '^% '; Start-Sleep -Milliseconds 700
    Check 'Подсказка исчезает вместе со скрытой панелью' (-not (ById 'Tip' 0.3) -and @([Native]::Affinity($script:App.Id) | Where-Object { $_ -like '*Popup*' }).Count -eq 0) ([Native]::Affinity($script:App.Id) -join ', ')
    & $away; Ses-Hot '^% '; [void](ById 'Camera' 5)
    # Меню одно и то же: при новом открытии оно обязано показать свежее состояние, а сразу после Esc — открыться.
    $halo = { Press-Id 'More'; Press-Id 'MorePointer'; $item = Ses-Wait 'PointerHalo' 5; $item.GetCurrentPattern([System.Windows.Automation.TogglePattern]::Pattern).Current.ToggleState }
    $was = & $halo; Press-Id 'PointerHalo'; Start-Sleep -Milliseconds 500; $now = & $halo; Press-Id 'PointerHalo'; Start-Sleep -Milliseconds 500; $again = & $halo
    Check 'Вложенное меню при новом открытии показывает новое состояние' ($was -ne $now -and $was -eq $again) "$was -> $now -> $again"
    Keys '{ESC}'; Keys '{ESC}'; Start-Sleep -Milliseconds 400
    # Подменю «Снимок» есть и на широкой панели, но скрыто: стрелки не должны на нём спотыкаться.
    Press-Id 'More'; $path = @(1..6 | ForEach-Object { Keys '{DOWN}'; $UIA::FocusedElement.Current.AutomationId }); $stop = [array]::IndexOf($path, 'MorePointer')
    Check 'Стрелки проходят «Ещё» без пустых остановок' ($stop -ge 0 -and 'MoreShots' -notin $path -and '' -notin $path -and @($path | Select-Object -Unique).Count -eq $path.Count) ($path -join ' > ')
    Keys '{ESC}'; Start-Sleep -Milliseconds 400; [void](Use-Element (ById 'CameraModes')); [void](Ses-Wait 'ShotMonitor' 5)
    Ses-Hot '{ESC}'; Start-Sleep -Milliseconds 40; [void](Use-Element (ById 'CameraModes')); Start-Sleep -Milliseconds 600
    Check 'Меню открывается и сразу после закрытия' ([bool](Ses-Wait 'ShotMonitor' 3)); Keys '{ESC}'; Start-Sleep -Milliseconds 400
    $steps = [ordered]@{
        'меню снимка' = { Press-Id 'CameraModes'; [void](Ses-Wait 'ShotMonitor' 5); Keys '{ESC}'; Start-Sleep -Milliseconds 400 }
        'меню, закрытое щелчком мимо' = { Press-Id 'CameraModes'; [void](Ses-Wait 'ShotMonitor' 5); [Native]::Hover(5, 900); [Native]::Press(); Start-Sleep -Milliseconds 40; [Native]::Release(); Start-Sleep -Milliseconds 500 }
        'меню «Ещё» с вложенным' = { Press-Id 'More'; Press-Id 'MorePointer'; [void](Ses-Wait 'PointerHalo' 5); Keys '{ESC}'; Keys '{ESC}'; Start-Sleep -Milliseconds 400 }
        'подсказка' = { if (& $hover) { $script:Tips++ }; & $away }
    }; $script:Tips = 0
    foreach ($name in $steps.Keys) {
        1..3 | ForEach-Object { & $steps[$name] }; & $away; Start-Sleep 3; $before = [HandleTypes]::Count($script:App.Handle)
        1..15 | ForEach-Object { & $steps[$name] }; & $away; Start-Sleep 3; $after = [HandleTypes]::Count($script:App.Handle)
        Check "Стабильность: $name, 15 раз без роста дескрипторов" ($after['Composition'] - $before['Composition'] -le 4 -and $after['Event'] - $before['Event'] -le 8) ([HandleTypes]::Growth($before, $after))
    }
    Check 'Подсказка появилась каждый раз' ($script:Tips -eq 18) "раз: $script:Tips из 18"
} }

Section 'Стабильность: занятый процессор' { Ses-Guard 'нагрузка' {
    Ses-Start 'load' @{ audio = (Ses-Audio $true $false) }; Pick-Scene; Start-Tone 440; $load = @(); $clock = Ses-Record
    try {
        $load = @(1..[Environment]::ProcessorCount | ForEach-Object { Start-Process powershell -PassThru -WindowStyle Hidden -ArgumentList '-NoProfile', '-Command', 'while ($true) { }' })
        Ses-At $clock 45
    } finally { foreach ($p in $load) { if (-not $p.HasExited) { $p.Kill() } } }
    $wall = $clock.Elapsed.TotalSeconds; $clip = Probe (Ses-Stop).FullName '--tone', '440'; $levels = @(Ses-Levels $clip '440'); $middle = ($levels | Sort-Object)[[int]($levels.Count / 2)]
    $holes = @($levels | Where-Object { $_ -lt 0.5 * $middle }).Count
    Check 'Стабильность: под нагрузкой звук без провалов' ($levels.Count -ge 400 -and $middle -gt 0.02 -and $holes -eq 0) "провалов $holes, $(Ses-Range $levels)"
    Check 'Стабильность: под нагрузкой картинка не замирает' ($clip.maxGap -lt 1) "наибольший разрыв $($clip.maxGap) с, кадров $($clip.frames)"
    Check 'Стабильность: под нагрузкой ролик той же длины' ([Math]::Abs($clip.duration - $wall) -lt 1.5) ('ролик {0:n2} с, по часам {1:n2} с' -f $clip.duration, $wall)
    $journal = @(Get-ChildItem "$($script:Data)\logs" -Filter *.log -Recurse | Get-Content -Encoding UTF8 | Where-Object { $_ -match 'record\.(stall|flush|dropped)' })
    Write-Host "Журнал: $($journal -join ' | ')"
} }
