# Долгая запись (цели стабильности, docs\PRODUCT.md, раздел 15): экран 1920 × 1080, движущаяся сцена, два источника
# звука, паузы и снимки, потери кадров и расхождение вспышки с импульсом.
# Минуты записи задаёт SK_LONG_MINUTES. Приёмочные 120 минут: 10 пауз и 30 снимков; по умолчанию 3 минуты: 3 и 6.
. "$PSScriptRoot\session-lib.ps1"

$longMinutes = $(if ($env:SK_LONG_MINUTES) { [double]$env:SK_LONG_MINUTES } else { 3 })
$longShare = [Math]::Min(1.0, [Math]::Max(0.0, ($longMinutes - 3) / 117))
$longPauses = [int][Math]::Floor(3 + 7 * $longShare); $longShots = [int][Math]::Floor(6 + 24 * $longShare)

Section "Долгая запись: $longMinutes мин, пауз $longPauses, снимков $longShots" {
    Add-Type -Namespace Sk -Name LongPower -MemberDefinition '[System.Runtime.InteropServices.DllImport("kernel32.dll")] public static extern uint SetThreadExecutionState(uint flags);'
    $tag = "Долгая $longMinutes мин"
    # Ролик и фрагменты двухчасовой записи занимают гигабайты: у машины CI свободнее рабочий диск, а не профиль.
    $folder = Join-Path $(if ($env:RUNNER_TEMP) { $env:RUNNER_TEMP } else { $env:TEMP }) 'sk-long'
    try {
        # ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED: экран и машина не засыпают, настройки не меняются.
        [void][Sk.LongPower]::SetThreadExecutionState([uint32]2147483651)
        Remove-Item $folder -Recurse -Force -ErrorAction SilentlyContinue; New-Item -ItemType Directory -Force $folder | Out-Null
        Write-Host ('Свободно под долгую запись: {0:n1} ГБ' -f ((New-Object IO.DriveInfo ([IO.Path]::GetPathRoot($folder))).AvailableFreeSpace / 1GB))
        Ses-Guard 'долгая' {
            # Громкость микрофона 0,35: два пути одного сигнала в любой фазе не гасят друг друга.
            $audio = Ses-Audio $true $true; $audio.inputGain = 0.35
            Ses-Start 'long' @{ audio = $audio; folders = @{ mode = 'shared'; shared = $folder; cloudNoticeShown = $true } }
            $script:Files = $folder; Remove-Item "$($script:Data)\logs\events*.log" -Force -ErrorAction SilentlyContinue
            Press-Id 'Source'; Press-Id 'SourceTabScreen'; [void](Use-Element (ById 'SourceMonitor1' 5)); Start-Sleep -Milliseconds 500; Keys '{ESC}'
            $flash = Start-Process powershell -PassThru -ArgumentList '-NoProfile', '-WindowStyle', 'Hidden', '-ExecutionPolicy', 'Bypass',
                '-File', "$PSScriptRoot\..\test-window.ps1", '-Title', 'Вспышка', '-Flash'
            try {
                $load = Start-Process powershell -PassThru -WindowStyle Hidden -ArgumentList '-NoProfile', '-ExecutionPolicy', 'Bypass',
                    '-File', "$PSScriptRoot\..\cpu-log.ps1", '-Path', "`"$($out.FullName)\долгая-нагрузка.txt`""
                Start-Sleep 3; Front-Window (Ses-Window $flash 'Вспышка'); Start-Tone 440
                $pictures = (Pictures).Count; $total = 60 * $longMinutes; $clock = Ses-Record; Ses-At $clock 1.5
                $mic = Ses-Meter 'Microphone'; $speaker = Ses-Meter 'Speaker'
                Check "${tag}: оба источника звука отдают сигнал" ($mic -ge 15 -and $speaker -ge 15) "точек шкалы: микрофон $mic, динамик $speaker"
                # Снимки и паузы равномерно по времени записи: паузы в него не входят.
                $plan = @(
                    for ($i = 1; $i -le $longShots; $i++) { [pscustomobject]@{ at = $total * ($i - 0.5) / $longShots; shot = $true } }
                    for ($i = 1; $i -le $longPauses; $i++) { [pscustomobject]@{ at = $total * $i / ($longPauses + 1); shot = $false } })
                $live = 0.0; $mark = 0.0; $shots = 0; $paused = 0
                foreach ($item in $plan | Sort-Object at) {
                    Ses-At $clock ($mark + $item.at - $live)
                    if ($script:App.HasExited -or -not (Ses-Wait 'Pause' 5)) { throw "Запись не идёт: пауз $paused, снимков $shots" }
                    if ($item.shot) { Press-Id 'Camera'; $shots++; continue }
                    $live += $clock.Elapsed.TotalSeconds - $mark; Ses-Hot '^%p'
                    if (-not (Ses-Wait 'Resume' 5)) { throw "Пауза не включилась: пауз $paused, снимков $shots" }
                    Start-Sleep 5; Ses-Hot '^%p'; $mark = $clock.Elapsed.TotalSeconds
                    if (Ses-Wait 'Pause' 5) { $paused++ }
                }
                Ses-At $clock ($mark + $total - $live); $live += $clock.Elapsed.TotalSeconds - $mark
                $known = @(Ses-Videos | ForEach-Object FullName); Press-Id 'Stop'; $file = Ses-NewVideo $known $folder 900
            } finally { foreach ($p in $flash, $load) { if ($p -and -not $p.HasExited) { $p.Kill() } } }
            Stop-Tone
            Check "${tag}: пауз $longPauses и снимков $longShots без аварии и зависания" (
                $paused -eq $longPauses -and $shots -eq $longShots -and [bool](ById 'Record' 30) -and -not $script:App.HasExited) "пауз $paused, снимков $shots"
            Check "${tag}: все снимки сохранены" ((Pictures).Count - $pictures -eq $longShots) "PNG $((Pictures).Count - $pictures) из $longShots"

            $clip = Probe $file.FullName '--tone', '440', '--beep', '1000', '--area', '1300,680,60,60,FFFFFF', '--area', '880,750,20,20,000000'
            Check "${tag}: длительность ролика сходится с временем записи без пауз" ($live -ge $total -and [Math]::Abs($clip.duration - $live) -le 1 + 0.4 * $longPauses) (
                'файл {0:n1} с, шла запись {1:n1} с, задано {2:n0} с' -f $clip.duration, $live, $total)
            Check "${tag}: разрывов видео нет, в том числе в местах снимков" (
                $clip.frames -ge 100 -and $clip.maxGap -lt 0.2 -and $clip.lastFrame -ge $clip.duration - 0.2) "кадров $($clip.frames), maxGap $($clip.maxGap) с"
            Check "${tag}: сцена в ролике движется" ($clip.areas[1].match -gt 0 -and $clip.areas[1].miss -gt 0) (
                "полоса в участке на $($clip.areas[1].match) кадрах, вне его на $($clip.areas[1].miss)")
            $levels = @(Ses-Levels $clip '440'); $holes = @($levels | Where-Object { $_ -lt 0.05 }).Count
            # Окно 0,1 с на стыке паузы может сложить тон в противофазе.
            Check "${tag}: звук без провалов (не считая до одного окна 0,1 с на паузу)" ($levels.Count -ge 10 * $live - 50 -and $holes -le $longPauses) (
                "$(Ses-Range $levels), провалов $holes")

            $log = "$($script:Data)\logs\events*.log"
            $started = @(Select-String $log -Pattern 'record\.state recording' -ErrorAction SilentlyContinue).Count
            $lost = [int](Select-String $log -Pattern 'record\.dropped (\d+)' -ErrorAction SilentlyContinue |
                ForEach-Object { [int]$_.Matches[0].Groups[1].Value } | Measure-Object -Sum).Sum
            Check "${tag}, плавность (предварительно, не контрольный ПК): по журналу потеряно меньше 1 % кадров" (
                $started -gt 0 -and $lost -lt 0.01 * $live * 30) ('потеряно {0} из {1:n0}, в ролике {2}' -f $lost, ($live * 30), $clip.frames)

            # Каждой вспышке ближайший импульс. Самый долгий кусок ролика без пары выдаёт пропажу в начале, после паузы и в конце.
            # Числа из JSON приходят как decimal: без приведения [Math]::Max не выберет перегрузку.
            $beeps = [double[]]@($clip.beeps); $flashes = [double[]]@($clip.areas[0].onsets); $worst = 0.0; $sum = 0.0; $paired = 0; $last = 0.0; $hole = 0.0; $j = 0
            foreach ($at in $flashes) {
                if (-not $beeps.Count) { break }
                while ($j + 1 -lt $beeps.Count -and [Math]::Abs($beeps[$j + 1] - $at) -le [Math]::Abs($beeps[$j] - $at)) { $j++ }
                $d = $beeps[$j] - $at
                if ([Math]::Abs($d) -ge 1) { continue }
                $paired++; $sum += $d; $worst = [Math]::Max($worst, [Math]::Abs($d)); $hole = [Math]::Max($hole, $at - $last); $last = $at
            }
            $hole = [Math]::Max($hole, [double]$clip.duration - $last)
            # Вспышка раз в 5 с. Без пары остаются только половинки на границах пауз; пропажа звука или вспышек не проходит.
            $odd = 2 * $longPauses + 2
            $synced = $paired -ge [Math]::Floor(0.9 * $live / 5) -and $flashes.Count - $paired -le $odd -and $beeps.Count - $paired -le $odd -and
                $hole -le 15 -and $worst -le 0.1
            Check "${tag}, синхронизация (предварительно, вместе с задержкой источника сигнала): не более 100 мс" $synced (
                'худшее {0:n3} с, среднее «импульс минус вспышка» {1:n3} с, пар {2}, вспышек {3}, импульсов {4}, без пар не дольше {5:n1} с' -f
                    $worst, ($sum / [Math]::Max(1, $paired)), $paired, $flashes.Count, $beeps.Count, $hole)
        }
    } finally {
        [void][Sk.LongPower]::SetThreadExecutionState([uint32]2147483648)
        Remove-Item $folder -Recurse -Force -ErrorAction SilentlyContinue
    }
}
