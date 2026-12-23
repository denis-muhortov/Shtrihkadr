# Общие шаги сценариев session.ps1 и review.ps1: запуск, ожидания, звук, пиксели. Сам ничего не проверяет.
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

# ---- «Отключить» и «Включить» устройство звука, как в параметрах Windows. Открытого интерфейса для этого нет ----
Add-Type -TypeDefinition @'
using System; using System.Runtime.InteropServices;
[ComImport, Guid("f8679f50-850a-41cf-9c72-430f290290c8"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
interface IPolicyConfig {
    // Порядок методов задаёт таблицу вызовов; нужен только последний.
    void GetMixFormat(); void GetDeviceFormat(); void ResetDeviceFormat(); void SetDeviceFormat(); void GetProcessingPeriod(); void SetProcessingPeriod();
    void GetShareMode(); void SetShareMode(); void GetPropertyValue(); void SetPropertyValue(); void SetDefaultEndpoint();
    [PreserveSig] int SetEndpointVisibility([MarshalAs(UnmanagedType.LPWStr)] string id, int visible);
}
[ComImport, Guid("870af99c-171d-4f9e-af0d-e63df40c2bc9")] class PolicyConfigClient { }
public static class AudioEndpointSwitch {
    public static int Show(string id, bool on) {
        object client = new PolicyConfigClient();
        try { return ((IPolicyConfig)client).SetEndpointVisibility(id, on ? 1 : 0); } finally { Marshal.FinalReleaseComObject(client); }
    }
}
'@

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

# ---- Временный том: на нём можно кончиться месту, не трогая диск машины ----
$sesVhd = Join-Path $env:TEMP 'sk-disk.vhd'; $sesDiskpart = Join-Path $env:TEMP 'sk-diskpart.txt'
function Ses-Disk([int]$mb = 600) {
    $letter = 'T', 'U', 'V', 'W', 'X' | Where-Object { -not (Test-Path "${_}:\") } | Select-Object -First 1; Remove-Item $sesVhd -Force -ErrorAction SilentlyContinue
    [IO.File]::WriteAllLines($sesDiskpart, [string[]]@("create vdisk file=`"$sesVhd`" maximum=$mb type=expandable", "select vdisk file=`"$sesVhd`"", 'attach vdisk',
            'create partition primary', 'format fs=ntfs quick label=SKTEST', "assign letter=$letter"), [Text.Encoding]::ASCII)
    $text = & diskpart.exe /s $sesDiskpart; if (-not (WaitFor { Test-Path "${letter}:\" } 20)) { throw "Том не создан: $($text -join ' ')" }; $letter
}
function Ses-DiskOff {
    if ($script:App -and -not $script:App.HasExited) { $script:App.Kill(); [void]$script:App.WaitForExit(5000); $script:App = $null }
    [IO.File]::WriteAllLines($sesDiskpart, [string[]]@("select vdisk file=`"$sesVhd`"", 'detach vdisk'), [Text.Encoding]::ASCII)
    & diskpart.exe /s $sesDiskpart | Out-Null; Remove-Item $sesVhd, $sesDiskpart -Force -ErrorAction SilentlyContinue
}
# Занять место так, чтобы на томе осталось $leave байт.
function Ses-Fill([string]$letter, [long]$leave) {
    $drive = New-Object IO.DriveInfo $letter; $size = $drive.AvailableFreeSpace - $leave
    if ($size -gt 0) { & fsutil.exe file createnew "${letter}:\fill-$([Guid]::NewGuid().ToString('N')).bin" $size | Out-Null }
}
