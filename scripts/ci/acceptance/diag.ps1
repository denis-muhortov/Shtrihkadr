# Временный опыт: рост дескрипторов (пул или утечка) и место провалов звука (источник, захват или стык фрагментов).
. "$PSScriptRoot\session-lib.ps1"
Add-Type -TypeDefinition @'
using System; using System.IO; using System.Text; using System.Runtime.InteropServices; using System.Collections.Generic;
public static class RefTone {
    [DllImport("winmm.dll", CharSet = CharSet.Unicode)] static extern int mciSendString(string command, StringBuilder back, int size, IntPtr window);
    public static int Say(string command) { return mciSendString(command, null, 0, IntPtr.Zero); }
    // Амплитуда тона по окнам 0,1 с в WAV PCM 16 бит.
    public static double[] Levels(string path, double hz) {
        byte[] b = File.ReadAllBytes(path); int at = 12, channels = 1, rate = 48000, from = 0, size = 0;
        while (at + 8 <= b.Length) {
            string id = Encoding.ASCII.GetString(b, at, 4); int n = BitConverter.ToInt32(b, at + 4);
            if (id == "fmt ") { channels = BitConverter.ToInt16(b, at + 10); rate = BitConverter.ToInt32(b, at + 12); }
            if (id == "data") { from = at + 8; size = Math.Min(n, b.Length - from); break; }
            at += 8 + n + (n & 1);
        }
        int step = rate / 10, frame = channels * 2, total = size / frame; var levels = new List<double>();
        for (int start = 0; start + step <= total; start += step) {
            double re = 0, im = 0;
            for (int i = 0; i < step; i++) {
                double v = BitConverter.ToInt16(b, from + (start + i) * frame) / 32768.0, a = 2 * Math.PI * hz * i / rate;
                re += v * Math.Cos(a); im += v * Math.Sin(a);
            }
            levels.Add(2 * Math.Sqrt(re * re + im * im) / step);
        }
        return levels.ToArray();
    }
}
'@
function Diag-Load { 1..2 | ForEach-Object { Start-Process powershell -PassThru -WindowStyle Hidden -ArgumentList '-NoProfile', '-Command', 'while ($true) { }' } }
function Diag-Holes($levels) {
    $v = @($levels); if ($v.Count -lt 10) { return 'нет окон' }; $s = @($v | Sort-Object); $middle = $s[[int]($s.Count / 2)]; $bad = @()
    for ($i = 0; $i -lt $v.Count; $i++) { if ($v[$i] -lt 0.5 * $middle) { $bad += ('{0:n1} с={1:n3}' -f ($i / 10), $v[$i]) } }
    'медиана {0:n3}, окон {1}, провалов {2}: {3}' -f $middle, $v.Count, $bad.Count, (($bad | Select-Object -First 25) -join '; ')
}

Section 'Диаг · дескрипторы' { Ses-Guard 'диаг-циклы' {
    $audio = Ses-Audio $true $true; $audio.inputGain = 0.35; Ses-Start 'diag' @{ audio = $audio }; Pick-Scene; $first = $null
    foreach ($phase in 'спокойно', 'нагрузка', 'снова спокойно') {
        $load = @(); $series = @(); $clock = [Diagnostics.Stopwatch]::StartNew()
        try {
            if ($phase -eq 'нагрузка') { $load = @(Diag-Load) }
            for ($i = 1; $i -le 40 -and $clock.Elapsed.TotalSeconds -lt 400; $i++) {
                Ses-Hot '^%r'; if (-not (Ses-Wait 'Stop' 20)) { break }; Start-Sleep -Milliseconds 400
                Ses-Hot '^%p'; if (-not (Ses-Wait 'Resume' 15)) { break }; Ses-Hot '^%p'; if (-not (Ses-Wait 'Pause' 15)) { break }
                Start-Sleep -Milliseconds 400; Ses-Hot '^%s'; if (-not (Ses-Wait 'Record' 40)) { break }; $script:App.Refresh(); $series += $script:App.HandleCount
                if (-not $first -and $i -eq 10) { $first = [HandleTypes]::Count($script:App.Handle) }
            }
        } finally { foreach ($p in $load) { if (-not $p.HasExited) { $p.Kill() } } }
        $now = [HandleTypes]::Count($script:App.Handle)
        Check "Диаг $phase" ($series.Count -eq 40) ("циклов $($series.Count) за {0:n0} с, потоков $($script:App.Threads.Count); от 10-го цикла: $([HandleTypes]::Growth($first, $now)); ряд: $($series -join ' ')" -f $clock.Elapsed.TotalSeconds)
    }
    $rest = [Diagnostics.Stopwatch]::StartNew()
    foreach ($second in 15, 30, 60, 90, 120, 180) {
        Ses-At $rest $second; $script:App.Refresh()
        Check "Диаг отдых $second с" $true "дескрипторов $($script:App.HandleCount), потоков $($script:App.Threads.Count); от 10-го цикла: $([HandleTypes]::Growth($first, [HandleTypes]::Count($script:App.Handle)))"
    }
} }

Section 'Диаг · звук' { Ses-Guard 'диаг-звук' {
    $more = @{ audio = (Ses-Audio $true $false) }
    foreach ($case in 'спокойно-1', 'нагрузка-1', 'спокойно-2', 'нагрузка-2') {
        Ses-Start "diag-$case" $more; Pick-Scene; Start-Tone 440; $load = @(); $wav = "$out\$case.wav"
        $codes = @([RefTone]::Say('open new type waveaudio alias ref'), [RefTone]::Say('set ref bitspersample 16 channels 1 samplespersec 48000 bytespersec 96000 alignment 2'), [RefTone]::Say('record ref'))
        $reference = [Diagnostics.Stopwatch]::StartNew(); $clock = Ses-Record; $shift = $reference.Elapsed.TotalSeconds
        try { if ($case -like 'нагрузка*') { $load = @(Diag-Load) }; Ses-At $clock 60 } finally { foreach ($p in $load) { if (-not $p.HasExited) { $p.Kill() } } }
        $codes += [RefTone]::Say('stop ref'); $codes += [RefTone]::Say("save ref `"$wav`""); $codes += [RefTone]::Say('close ref')
        $clip = Probe (Ses-Stop).FullName '--tone', '440'; Stop-Tone
        Check "Диаг звук ${case}: ролик" $true "$(Diag-Holes $clip.tones.'440'); длительность $($clip.duration) с, maxGap $($clip.maxGap)"
        $text = $(if (Test-Path $wav) { Diag-Holes ([RefTone]::Levels($wav, 440)) } else { "нет файла" })
        Check "Диаг звук ${case}: контрольная запись" $true ("$text; начало ролика на {0:n2} с контрольной; коды $($codes -join ',')" -f $shift)
        Remove-Item $wav -Force -ErrorAction SilentlyContinue; Stop-App; $script:App = $null
    }
} }

# Без нагрузки: растёт ли число дескрипторов от показанной карточки, от меню или от самой записи.
Section 'Диаг2 · карточка, меню или запись' { Ses-Guard 'диаг-карточка' {
    $audio = Ses-Audio $true $false; Ses-Start 'diag2' @{ audio = $audio }; Pick-Scene
    $steps = [ordered]@{
        'разогрев' = { Ses-Hot '^%r'; [void](Ses-Wait 'Stop' 20); Start-Sleep -Milliseconds 600; Ses-Hot '^%s'; [void](Ses-Wait 'Record' 40); Start-Sleep 3 }
        'запись без ожидания' = { Ses-Hot '^%r'; [void](Ses-Wait 'Stop' 20); Start-Sleep -Milliseconds 600; Ses-Hot '^%s'; [void](Ses-Wait 'Record' 40) }
        'запись и 3 с' = { Ses-Hot '^%r'; [void](Ses-Wait 'Stop' 20); Start-Sleep -Milliseconds 600; Ses-Hot '^%s'; [void](Ses-Wait 'Record' 40); Start-Sleep 3 }
        'только меню' = { Press-Id 'CameraModes'; [void](Ses-Wait 'ShotMonitor' 5); Start-Sleep -Milliseconds 500; Keys '{ESC}'; Start-Sleep 1 }
        'снимок и 3 с' = { Press-Id 'CameraModes'; Press-Id 'ShotMonitor'; [void](Ses-Wait 'CardTitle-shot' 10); Start-Sleep 3 }
        'снимок и 9 с' = { Press-Id 'CameraModes'; Press-Id 'ShotMonitor'; [void](Ses-Wait 'CardTitle-shot' 10); Start-Sleep 9 }
    }
    foreach ($name in $steps.Keys) {
        $script:App.Refresh(); $before = [HandleTypes]::Count($script:App.Handle); $memory = $script:App.PrivateMemorySize64 / 1MB
        $count = $(if ($name -eq 'снимок и 9 с') { 8 } else { 15 }); for ($i = 0; $i -lt $count; $i++) { & $steps[$name] }
        Start-Sleep 5; $script:App.Refresh(); $after = [HandleTypes]::Count($script:App.Handle)
        Check "Диаг2 $name" $true ('раз {0}; память {1:n1} -> {2:n1} МБ; всего {3}; {4}' -f $count, $memory, ($script:App.PrivateMemorySize64 / 1MB), $script:App.HandleCount, [HandleTypes]::Growth($before, $after))
    }
} }
