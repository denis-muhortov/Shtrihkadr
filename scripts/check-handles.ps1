# Растут ли дескрипторы программы от записи к записи. Можно запускать на рабочем компьютере: сценарий работает
# только со своей копией программы, своими окном, настройками и папкой, а мышь, чужие окна и параметры Windows не
# трогает. Серии menu и panel шлют клавиши, только когда впереди своё окно. Звук включает только серия sound: играет тихий тон и пишет звук компьютера, микрофон закрыт всегда.
# Серия из 50 записей идёт около двух минут, и всё это время Штрихкадром пользоваться нельзя.
#
#   scripts\check-handles.ps1                      # серии uia, hotkey, quiet по 50 циклов и меню
#   scripts\check-handles.ps1 -Series trace        # какой код открыл дескрипторы, которые остались
#   scripts\check-handles.ps1 -Series noPause,noCheck,screenshots -Cycles 20
#   scripts\check-handles.ps1 -Series hotkeyLight,sound   # как uia, но командами клавиш; как quiet, но со звуком
#   scripts\check-handles.ps1 -Series software,hardware    # та же запись, но вид кодировщика задан (с версии 1.0.1)
#   scripts\check-handles.ps1 -Series idle,idleAfter,idleTray -IdleMinutes 20   # простой: без записей, после пяти, в трее
#   scripts\check-handles.ps1 -Series messages     # экран, тема, блокировка и сон сообщениями своему окну
#   scripts\check-handles.ps1 -Series system       # операции Windows по одной, без программы
#   scripts\check-handles.ps1 -Series panel        # не дескрипторы: язычок поверх развёрнутого окна и подсказки (с версии 1.1.1)
#   scripts\check-handles.ps1 -Series settings     # не дескрипторы: окно настроек открывается, все разделы работают
#
# Итог в папке -Out: отчёт.txt, measurements.csv, types.txt, trace.txt. В них нет путей, заголовков окон и кадров.
param(
    [string]$Exe = '',      # Shtrihkadr.exe; по умолчанию собранный, иначе установленный
    [string]$Probe = '',    # media_probe.exe: разбирает каждый ролик; без него проверяется только длина файла
    [ValidateSet('uia', 'hotkey', 'quiet', 'menu', 'trace', 'noPause', 'noCheck', 'screenshots', 'lightQuiet', 'hotkeyLight', 'sound', 'software', 'hardware', 'idle', 'idleAfter', 'idleTray', 'messages', 'system', 'panel', 'settings')]
    [string[]]$Series = @('uia', 'hotkey', 'quiet', 'menu'),
    [ValidateRange(10, 500)][int]$Cycles = 50,
    [ValidateRange(5, 600)][int]$IdleMinutes = 20,  # длина простоя в сериях idle
    [int[]]$After = @(4, 8, 30),  # через сколько секунд после серии посчитать ещё раз
    [string]$Out = 'artifacts\handles'
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root
$reports = $Out  # ui-lib.ps1 заводит свою $out, а регистр в именах PowerShell не различает
$local = Join-Path $env:LOCALAPPDATA 'Programs\Shtrihkadr\Shtrihkadr.exe'
if (-not $Exe) { $Exe = @("$root\build\bin\Release\Shtrihkadr\Shtrihkadr.exe", $local) | Where-Object { Test-Path $_ } | Select-Object -First 1 }
if (-not $Exe -or -not (Test-Path $Exe)) { throw 'Не найден Shtrihkadr.exe: соберите программу или укажите -Exe' }
if (-not $Probe) { $Probe = @("$root\build\probe\media_probe.exe", "$root\build\bin\Release\media_probe\media_probe.exe") | Where-Object { Test-Path $_ } | Select-Object -First 1 }
# Вторая копия в одном сеансе не запускается, а чужой управлять нельзя.
if (Get-Process Shtrihkadr -ErrorAction SilentlyContinue) { throw 'Штрихкадр уже открыт. Закройте его сами и повторите: сценарий не трогает чужую копию.' }

. "$PSScriptRoot\ci\ui-lib.ps1"
. "$PSScriptRoot\ci\tone.ps1"
. "$PSScriptRoot\handles\types.ps1"
. "$PSScriptRoot\handles\growth.ps1"
. "$PSScriptRoot\handles\idle.ps1"
. "$PSScriptRoot\handles\panel.ps1"
. "$PSScriptRoot\handles\settings.ps1"
$Out = (New-Item -ItemType Directory -Force $reports).FullName
Add-Type -TypeDefinition @'
using System; using System.Runtime.InteropServices;
public static class OwnWindow {
    delegate bool EnumProc(IntPtr window, IntPtr data);
    [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc callback, IntPtr data);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr window, out uint process);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetClassName(IntPtr window, System.Text.StringBuilder text, int size);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr window, uint message, IntPtr w, IntPtr l);
    // Окно указанного класса, принадлежащее именно этому процессу.
    public static IntPtr Find(int process, string name) {
        IntPtr found = IntPtr.Zero;
        EnumWindows((w, d) => {
            uint owner; GetWindowThreadProcessId(w, out owner); if (owner != process) return true;
            var text = new System.Text.StringBuilder(64); GetClassName(w, text, 64);
            if (text.ToString() != name) return true;
            found = w; return false;
        }, IntPtr.Zero);
        return found;
    }
    public static int Owner(IntPtr window) { uint owner; GetWindowThreadProcessId(window, out owner); return (int)owner; }
}
'@

# drive: чем подаются команды. watch: откуда известно состояние. В quiet дерево интерфейса после выбора окна не читается.
$plans = @{
    uia         = @{ theme = 'light'; drive = 'uia'; watch = 'uia'; close = $true }
    hotkey      = @{ theme = 'dark'; drive = 'hotkey'; watch = 'uia' }
    hotkeyLight = @{ theme = 'light'; drive = 'hotkey'; watch = 'uia'; close = $true }
    quiet       = @{ theme = 'dark'; drive = 'hotkey'; watch = 'journal' }
    lightQuiet  = @{ theme = 'light'; drive = 'hotkey'; watch = 'journal' }
    sound       = @{ theme = 'dark'; drive = 'hotkey'; watch = 'journal'; speaker = $true }
    noPause     = @{ theme = 'dark'; drive = 'hotkey'; watch = 'journal'; noPause = $true }
    noCheck     = @{ theme = 'dark'; drive = 'hotkey'; watch = 'journal'; noCheck = $true }
    screenshots = @{ theme = 'dark'; drive = 'hotkey'; watch = 'journal'; screenshots = $true }
    trace       = @{ theme = 'dark'; drive = 'hotkey'; watch = 'journal'; trace = $true }
    software    = @{ theme = 'dark'; drive = 'hotkey'; watch = 'journal'; encoder = 'software' }
    hardware    = @{ theme = 'dark'; drive = 'hotkey'; watch = 'journal'; encoder = 'hardware' }
    menu        = @{ theme = 'dark'; menu = $true }
    panel       = @{ theme = 'dark'; panel = $true }   # панель откреплена и свёрнута
    settings    = @{ theme = 'dark'; settings = $true; trace = $true }
    idle        = @{ theme = 'dark'; idle = $true; records = 0 }
    idleAfter   = @{ theme = 'dark'; idle = $true; records = 5; drive = 'hotkey'; watch = 'journal' }
    idleTray    = @{ theme = 'dark'; idle = $true; records = 5; drive = 'hotkey'; watch = 'journal'; tray = $true }
    messages    = @{ theme = 'dark'; messages = $true; drive = 'hotkey'; watch = 'journal' }
}
$rows = New-Object System.Collections.Generic.List[string]; $rows.Add('series,cycle,handles,private_MiB,elapsed_s,threads,user,gdi')
$typeLines = New-Object System.Collections.Generic.List[string]; $encoders = @()
$work = Join-Path $env:TEMP "shtrihkadr-handles-$([Guid]::NewGuid().ToString('N'))"
$sceneName = "Тестовая сцена $([Guid]::NewGuid().ToString('N').Substring(0, 6))"

function Start-Own([string]$name, $plan) {
    $script:Data = Join-Path $work $name; $script:Files = Join-Path $script:Data 'files'
    New-Item -ItemType Directory -Force $script:Files | Out-Null
    $settings = @{
        general = @{ theme = $plan.theme; firstRunDone = $true; autostartAsked = $true; alwaysOnTop = -not $plan.panel }; panel = @{ compact = [bool]$plan.panel }; folders = @{ mode = 'shared'; shared = $script:Files }
        video = @{ countdown = 0; fps = 30; checkBeforeStart = -not $plan.noCheck }; pointer = @{ showCursor = $false }
        audio = @{ speaker = [bool]$plan.speaker; microphone = $false; windowAudioNoticeShown = $true }
    }
    [IO.File]::WriteAllText("$($script:Data)\settings.json", ($settings | ConvertTo-Json -Depth 5))
    $saved = @{}; foreach ($key in 'SK_DATA_DIR', 'SK_UI_SCREENSHOTS', 'SK_TOUCH', 'SK_ENCODER', 'SK_TRACE_ERRORS') { $saved[$key] = [Environment]::GetEnvironmentVariable($key) }
    $env:SK_DATA_DIR = $script:Data; $env:SK_TOUCH = $null; $env:SK_ENCODER = $plan.encoder; $env:SK_TRACE_ERRORS = $(if ($plan.trace) { '1' } else { $null }); $env:SK_UI_SCREENSHOTS = $(if ($plan.screenshots) { '1' } else { $null })
    try { $script:App = Start-Process -FilePath $Exe -PassThru } finally { foreach ($key in $saved.Keys) { [Environment]::SetEnvironmentVariable($key, $saved[$key]) } }
    [void]$script:App.Handle
    if (-not (ById $(if ($plan.panel) { 'Expand' } else { 'Record' }) 30)) { throw 'Программа не показала панель' }
    $script:Host_ = [OwnWindow]::Find($script:App.Id, 'Shtrihkadr.Host')
    if ($script:Host_ -eq [IntPtr]::Zero) { throw 'Нет служебного окна программы' }
}
# Источник выбирается один раз до первого замера. Запись не начнётся, пока выбрана не наша сцена.
function Select-Own {
    [void](Use-Element (ById 'Source')); [void](Use-Element (ById 'SourceTabWindow'))
    $row = WaitFor {
        foreach ($window in Roots) { foreach ($e in $window.FindAll($Descendants, [System.Windows.Automation.Condition]::TrueCondition)) {
            if ($e.Current.AutomationId -like 'SourceWindow*' -and $e.Current.Name -like "*$sceneName*") { return $e }
        } }
    } 15
    if (-not $row) { throw 'Тестового окна нет в списке источников' }
    [void](Use-Element $row); Start-Sleep -Milliseconds 500; [void](Use-Element (ById 'SourceDone' 2)); Start-Sleep -Milliseconds 500
    if ((ById 'Source').Current.Name -notlike "*$sceneName*") { throw 'Выбран посторонний источник: замер остановлен' }
}
function Journal-Lines {
    $path = "$($script:Data)\logs\events.log"; if (-not (Test-Path $path)) { return @() }
    $stream = [IO.File]::Open($path, 'Open', 'Read', 'ReadWrite, Delete')
    try { (New-Object IO.StreamReader $stream).ReadToEnd() -split "`n" } finally { $stream.Dispose() }
}
function Journal-Count([string]$event) { @(Journal-Lines | Where-Object { $_ -like "*$event*" }).Count }
$commands = @{ Record = 2; Pause = 3; Resume = 3; Stop = 4 }   # номера сочетаний в порядке HotkeyCommand, с единицы
function Send-Command($plan, [string]$button) {
    if ($plan.drive -eq 'uia') { if (-not (Use-Element (ById $button 10))) { throw "Кнопка $button недоступна" } }
    elseif (-not [OwnWindow]::PostMessage($script:Host_, 0x312, [IntPtr]$commands[$button], [IntPtr]::Zero)) { throw 'Служебное окно программы закрыто' }
}
# Состояние достигнуто: видна следующая кнопка либо в журнале появилась очередная запись.
function Wait-State($plan, [string]$button, [string]$event, [int]$count, [double]$seconds = 20) {
    $timer = [Diagnostics.Stopwatch]::StartNew()
    while ($timer.Elapsed.TotalSeconds -lt $seconds) {
        if ($script:App.HasExited) { throw "Программа завершилась с кодом $($script:App.ExitCode)" }
        if ($plan.watch -eq 'uia') { if (ById $button 0) { return } } elseif ((Journal-Count $event) -ge $count) { return }
        Start-Sleep -Milliseconds 20
    }
    throw "Нет перехода «$event» за $seconds с"
}
function Own-Videos { @(Get-ChildItem $script:Files -Filter *.mp4 -File | Where-Object { $_.Name -notlike 'assembly-*' -and $_.Length -gt 0 }) }
function Run-Cycle($plan, [int]$number) {
    $paused = Journal-Count 'record.state paused'; $ran = Journal-Count 'record.state recording'; $idle = Journal-Count 'record.state idle'; $files = (Own-Videos).Count
    Send-Command $plan 'Record'; Wait-State $plan 'Pause' 'record.state recording' ($ran + 1); Start-Sleep -Milliseconds 300
    if (-not $plan.noPause) {
        Send-Command $plan 'Pause'; Wait-State $plan 'Resume' 'record.state paused' ($paused + 1); Start-Sleep -Milliseconds 100
        Send-Command $plan 'Resume'; Wait-State $plan 'Pause' 'record.state recording' ($ran + 2); Start-Sleep -Milliseconds 300
    }
    Send-Command $plan 'Stop'; Wait-State $plan 'Record' 'record.state idle' ($idle + 1) 40
    if (-not (WaitFor { (Own-Videos).Count -gt $files } 20)) { throw "Цикл ${number}: ролик не появился" }
    if ($plan.close) { [void](Use-Element (ById 'CardClose-saved' 2)) }
    Start-Sleep -Milliseconds 250
}
function Add-Sample([string]$name, [string]$cycle, $timer) {
    $p = $script:App; $p.Refresh()
    $rows.Add(('{0},{1},{2},{3},{4:n0},{5},{6},{7}' -f $name, $cycle, $p.HandleCount, [int]($p.PrivateMemorySize64 / 1MB), $timer.Elapsed.TotalSeconds, $p.Threads.Count,
        [HandleTypes]::GetGuiResources($p.Handle, 1), [HandleTypes]::GetGuiResources($p.Handle, 0)))
    [pscustomobject]@{ Handles = $p.HandleCount; Memory = [int]($p.PrivateMemorySize64 / 1MB) }
}
function Test-Videos([string]$name, [int]$expected) {
    $files = Own-Videos; $bad = 0; $sizes = @()
    foreach ($file in $files) {
        if (-not $Probe) { continue }
        $clip = (& $Probe $file.FullName) -join '' | ConvertFrom-Json
        if (-not $clip.ok -or $clip.frames -lt 5 -or $clip.duration -le 0) { $bad++ } else { $sizes += "$($clip.width)x$($clip.height)" }
    }
    $left = @(Get-ChildItem $script:Files -Recurse -File).Count - $files.Count
    $parts = @(Get-ChildItem "$($script:Data)\sessions" -Recurse -File -ErrorAction SilentlyContinue | Where-Object Extension -eq '.mp4').Count
    $locked = @($files | Where-Object { try { [IO.File]::Open($_.FullName, 'Open', 'ReadWrite', 'None').Dispose(); $false } catch { $true } }).Count
    Check "${name}: все ролики на месте, лишних и занятых файлов нет" ($files.Count -eq $expected -and $left -eq 0 -and $parts -eq 0 -and $locked -eq 0) "роликов $($files.Count) из $expected, лишних $left, фрагментов $parts, занято $locked"
    if ($Probe) { Check "${name}: каждый ролик декодируется" ($bad -eq 0 -and $files.Count -gt 0) "не читается $bad; размер $(@($sizes | Select-Object -Unique) -join ', ')" }
    else { Unchecked "${name}: декодирование роликов" 'нет media_probe.exe' }
}
function Run-Recordings([string]$name, $plan) {
    $timer = [Diagnostics.Stopwatch]::StartNew(); $handles = @(); $memory = @(); $types = @{}
    $start = Add-Sample $name '0' $timer; $types[0] = [HandleTypes]::Count($script:App.Handle)
    $marks = @(1, 5, 10, 25, $Cycles | Select-Object -Unique); $steady = 5
    for ($i = 1; $i -le $Cycles; $i++) {
        if ($plan.trace -and $i -eq $steady + 1) {
            $status = [HandleTypes]::StartTrace($script:App.Handle)
            Check "${name}: Windows ведёт журнал дескрипторов" ($status -ge 0) ('0x{0:X8}' -f $status)
        }
        Run-Cycle $plan $i; $sample = Add-Sample $name "$i" $timer; $handles += $sample.Handles; $memory += $sample.Memory
        if ($i -in $marks) { $types[$i] = [HandleTypes]::Count($script:App.Handle) }
    }
    $passed = 0; $later = @()
    foreach ($second in $After) { Start-Sleep -Seconds ($second - $passed); $passed = $second; $later += "$second с: $((Add-Sample $name "+$second" $timer).Handles)" }
    $types['после ожидания'] = [HandleTypes]::Count($script:App.Handle)
    $typeLines.Add("== $name"); $previous = 0
    foreach ($i in ($marks | Where-Object { $types[$_] }) + 'после ожидания') { $typeLines.Add("цикл $previous -> ${i}: $([HandleTypes]::Growth($types[$previous], $types[$i]))"); $previous = $i }
    $typeLines.Add("цикл 5 -> ${Cycles}, без ожидания: $([HandleTypes]::Growth($types[5], $types[$Cycles]))")
    if ($plan.trace) {
        $modules = @($script:App.Modules)
        $held = [HandleTypes]::Held($script:App.Handle, [long[]]@($modules | ForEach-Object { $_.BaseAddress.ToInt64() }), [long[]]@($modules | ForEach-Object { $_.ModuleMemorySize }), [string[]]@($modules | ForEach-Object ModuleName))
        [void][HandleTypes]::StopTrace($script:App.Handle)
        [IO.File]::WriteAllLines("$out\trace.txt", [string[]](@("Открыты после цикла $steady и не закрыты после цикла ${Cycles}:") + $held))
        Write-Host "Самые частые из оставшихся:"; $held | Select-Object -First 8 | ForEach-Object { Write-Host "  $_" }
    }
    $before = "до первой записи $($start.Handles); после серии $($later -join ', '); ряд: $($handles -join ' ')"
    if ($handles.Count -ge 50) {
        $g = Measure-HandleGrowth $handles
        Check "${name}: дескрипторы не растут устойчиво" $g.Steady "уровни $($g.Levels -join ' → '), типичный прирост $($g.Pace), между крайними $($g.Edges); $before"
        Check "${name}: память не растёт устойчиво" ($memory[$Cycles - 1] - $memory[4] -le 60) "после пятого цикла $($memory[4]) МиБ, после последнего $($memory[$Cycles - 1]) МиБ"
    } else {
        $pace = ($handles[-1] - $handles[4]) / ($handles.Count - 5)
        Write-Host ('{0}: короткая серия, {1:n2} дескриптора за запись после пятой; {2}' -f $name, $pace, $before)
        $script:Report += ('{0}: короткая серия, {1:n2} дескриптора за запись после пятой; {2}' -f $name, $pace, $before)
    }
    Write-Host "Типы с пятого по последний цикл: $([HandleTypes]::Growth($types[5], $types[$Cycles]))"
    Test-Videos $name $Cycles
}
# Контроль: меню «Ещё» 30 раз. Esc уходит только своему окну: если впереди чужое, замер прекращается.
function Run-Menu([string]$name) {
    $timer = [Diagnostics.Stopwatch]::StartNew(); $values = @()
    for ($i = 1; $i -le 33; $i++) {
        [void](Use-Element (ById 'More')); if (-not (ById 'MorePointer' 5)) { throw 'Меню «Ещё» не открылось' }
        if ([OwnWindow]::Owner([Native]::GetForegroundWindow()) -ne $script:App.Id) { Unchecked 'Меню 30 раз без роста' 'впереди чужое окно, клавиша Esc не отправлена'; return }
        [System.Windows.Forms.SendKeys]::SendWait('{ESC}'); Start-Sleep -Milliseconds 400
        # Незакрытое меню следующий вызов «Ещё» закрыл бы вместо того, чтобы открыть.
        if (ById 'MorePointer' 0) { throw 'Меню «Ещё» не закрылось по Esc' }
        if ($i -gt 3) { $values += (Add-Sample $name "$($i - 3)" $timer).Handles }
    }
    Check 'Меню 30 раз без роста дескрипторов' ($values[-1] - $values[0] -lt 15) "ряд: $($values -join ' ')"
}

$scene = $null
try {
    New-Item -ItemType Directory -Force $work | Out-Null
    $scene = Start-Process powershell -PassThru -ArgumentList '-NoProfile', '-WindowStyle', 'Hidden', '-ExecutionPolicy', 'Bypass', '-File', "`"$PSScriptRoot\ci\test-window.ps1`"", '-Title', "`"$sceneName`""
    $owner = New-Object System.Windows.Automation.PropertyCondition $UIA::ProcessIdProperty, $scene.Id
    if (-not (WaitFor { $UIA::RootElement.FindFirst([System.Windows.Automation.TreeScope]::Children, $owner) } 30)) { throw 'Тестовое окно не появилось' }
    $system = Get-CimInstance Win32_OperatingSystem; $script:Report += "Windows $($system.Version), $($system.Caption)"
    foreach ($card in Get-CimInstance Win32_VideoController) { $script:Report += "Видеокарта: $($card.Name), драйвер $($card.DriverVersion)" }
    $version = (Get-Item $Exe).VersionInfo.FileVersion; $script:Report += "Программа $version, SHA-256: $((Get-FileHash $Exe).Hash)"
    if (($Series -contains 'software' -or $Series -contains 'hardware') -and [version]$version -lt [version]'1.0.1') { throw "Вид кодировщика задаётся с версии 1.0.1, а проверяется $version" }
    foreach ($name in $Series) {
        Write-Host "== $name"; $script:Report += "== $name"
        if ($plans[$name]) { $script:Report += "тема $($plans[$name].theme), микрофон выключен, звук компьютера $(if ($plans[$name].speaker) { 'включён, играет тон 440 Гц' } else { 'выключен' })" }
        if ($name -eq 'system') { . "$PSScriptRoot\handles\operations.ps1"; Measure-Operations 50 | ForEach-Object { Write-Host $_; $script:Report += $_ }; continue }
        try {
            if ($plans[$name].speaker) { Start-Tone 440 600 }
            Start-Own $name $plans[$name]
            if ($plans[$name].menu) { Run-Menu $name } elseif ($plans[$name].panel) { Run-Panel $name } elseif ($plans[$name].settings) { Run-Settings $name } elseif ($plans[$name].idle) { Run-Idle $name $plans[$name] $IdleMinutes } elseif ($plans[$name].messages) { Run-Messages $name $plans[$name] } else { Select-Own; Run-Recordings $name $plans[$name] }
        } catch { Check "$name выполняется до конца" $false "$($_.Exception.Message) (строка $($_.InvocationInfo.ScriptLineNumber))" }
        finally {
            Stop-Tone
            if ($script:App -and -not $script:App.HasExited) {
                & $Exe --quit   # единственная копия в сеансе — наша
                if (-not $script:App.WaitForExit(15000)) { $script:App.Kill(); [void]$script:App.WaitForExit(5000) }
            }
            $encoders += @(Journal-Lines | Where-Object { $_ -match 'record\.encoder' } | ForEach-Object { ($_ -replace '^\S+ \S+ ').Trim() })
            if (Test-Path "$($script:Data)\logs\events.log") { Copy-Item "$($script:Data)\logs\events.log" "$out\events-$name.log" -Force }
            $script:App = $null
        }
    }
    if ($Series | Where-Object { $_ -notin 'system', 'menu', 'idle', 'panel', 'settings' }) { $script:Report += "Кодировщик: $(if ($encoders) { @($encoders | Group-Object | ForEach-Object { "$($_.Name) ×$($_.Count)" }) -join '; ' } else { 'программа его не назвала (версия до 1.0.1)' })" }
} finally {
    if ($scene -and -not $scene.HasExited) { $scene.Kill() }
    Remove-Item $work -Recurse -Force -ErrorAction SilentlyContinue
    [IO.File]::WriteAllLines("$out\отчёт.txt", [string[]]$script:Report)
    [IO.File]::WriteAllLines("$out\measurements.csv", [string[]]$rows.ToArray())
    [IO.File]::WriteAllLines("$out\types.txt", [string[]]$typeLines.ToArray())
}
Write-Host "Со сбоями: $script:Failed. Отчёт: $Out"
exit [Math]::Min($script:Failed, 1)
