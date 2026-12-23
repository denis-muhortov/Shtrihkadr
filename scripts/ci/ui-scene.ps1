# Искусственная сцена и общие действия сценариев. Подключается после ui-lib.ps1: ui-tests.ps1, ui-acceptance.ps1.
# Section учитывает $Only вызвавшего сценария.
# Консоль прячет сам powershell: скрытый запуск через Start-Process спрятал бы и окно сцены.
$scene = Start-Process powershell -PassThru -ArgumentList '-NoProfile', '-WindowStyle', 'Hidden', '-ExecutionPolicy', 'Bypass', '-File', "$PSScriptRoot\test-window.ps1"
$sceneOwner = New-Object System.Windows.Automation.PropertyCondition $UIA::ProcessIdProperty, $scene.Id
$sceneWindow = WaitFor {
    $UIA::RootElement.FindAll([System.Windows.Automation.TreeScope]::Children, $sceneOwner) |
        Where-Object { $_.Current.Name -like 'Тестовая сцена*' } | Select-Object -First 1
} 30
if (-not $sceneWindow) { throw 'Тестовая сцена не появилась' }
function SceneTitle { $sceneWindow.Current.Name }
function SceneClicks { [int]('0' + ((SceneTitle) -replace '\D')) }

function Section([string]$name, [scriptblock]$body) {
    if ($Only -and $name -notin $Only) { return }
    Write-Host "== $name"
    $script:Report += "== $name"
    try { & $body } catch {
        Check "$name выполняется до конца" $false "$($_.Exception.Message) $($_.InvocationInfo.PositionMessage -replace '\s+', ' ')"
        Shot "сбой-$($script:Failed)"
        Tree "сбой-$($script:Failed)"
    }
    if ($script:App -and $script:App.HasExited -and $script:App.ExitCode -ne 0) { Check "$name без аварийного завершения" $false "код $($script:App.ExitCode)" }
}
# Длительность ролика по данным Проводника, секунды.
function Duration([string]$path) {
    $folder = (New-Object -ComObject Shell.Application).NameSpace((Split-Path $path))
    [double]$folder.ParseName((Split-Path $path -Leaf)).ExtendedProperty('System.Media.Duration') / 1e7
}
function Videos { @(Get-ChildItem $script:Files -Filter *.mp4 -Recurse -ErrorAction SilentlyContinue) }
function Pictures { @(Get-ChildItem $script:Files -Filter *.png -Recurse -ErrorAction SilentlyContinue) }
function Close-Window { Keys '%{F4}' }

function Scene-Element([string]$name) {
    $condition = New-Object System.Windows.Automation.PropertyCondition $UIA::NameProperty, $name
    $sceneWindow.FindFirst($Descendants, $condition)
}
function Scene-Rect { $sceneWindow.Current.BoundingRectangle }
# Настоящий щелчок мышью по кнопке сцены, а не вызов через UI Automation.
function Click-Button {
    $r = (Scene-Element 'Кнопка сцены').Current.BoundingRectangle
    [void][Native]::SetCursorPos($r.X + $r.Width / 2, $r.Y + $r.Height / 2); Start-Sleep -Milliseconds 100
    [Native]::Press(); Start-Sleep -Milliseconds 50; [Native]::Release(); Start-Sleep -Milliseconds 300
}

# Строка списка по началу идентификатора и части имени: к идентификатору строки добавлен её номер.
function Search-Like([string]$id, [string]$name) {
    foreach ($root in Roots) {
        foreach ($e in $root.FindAll($Descendants, [System.Windows.Automation.Condition]::TrueCondition)) {
            if ($e.Current.AutomationId -like "$id*" -and $e.Current.Name -like $name) { return $e }
        }
    }
}
# Заголовок сообщения с этим тегом. Диктор слышит перед ним «Внимание:» или «Ошибка:».
function Card-Title([string]$tag, [double]$seconds = 5) {
    $title = ById "CardTitle-$tag" $seconds
    if ($title) { $title.Current.Name } else { '' }
}

function Pick-Scene {
    Press-Id 'Source'
    Press-Id 'SourceTabWindow'
    $row = WaitFor { Search-Like 'SourceWindow' '*Тестовая сцена*' } 10
    Check 'Окно сцены есть в списке источников' ([bool]$row)
    [void](Use-Element $row)
    Start-Sleep -Milliseconds 500
    Keys '{ESC}'
}

# Открыть «Скрыть участок» и обвести код сцены, не применяя.
function Draw-Mask {
    Press-Id 'More'; Press-Id 'MoreMasks'
    $canvas = ById 'MaskCanvas' 10
    Check 'Редактор масок открылся' ([bool]$canvas)
    if (-not $canvas) { throw 'Нет холста масок' }
    # Кадр вписан в холст с сохранением пропорций и стоит по центру.
    $c = $canvas.Current.BoundingRectangle
    $r = Scene-Rect
    $k = [Math]::Min($c.Width / $r.Width, $c.Height / $r.Height)
    $x = $c.X + ($c.Width - $r.Width * $k) / 2
    $y = $c.Y + ($c.Height - $r.Height * $k) / 2
    Drag ($x + $r.Width * $k * 0.03) ($y + $r.Height * $k * 0.48) ($x + $r.Width * $k * 0.52) ($y + $r.Height * $k * 0.67)
}

# ---- Ролики: содержимое разбирает media_probe (tests\probe\main.cpp) ----
function Newest-Video { Videos | Sort-Object LastWriteTime | Select-Object -Last 1 }
function Newest-Picture { Pictures | Sort-Object LastWriteTime | Select-Object -Last 1 }
# Остановить запись и дождаться файла. Возвращает файл или пусто.
function Stop-Recording([double]$seconds = 30) {
    $known = @(Videos | ForEach-Object FullName)
    Press-Id 'Stop'
    $file = WaitFor { Videos | Where-Object { $_.FullName -notin $known -and $_.Length -gt 0 } | Select-Object -First 1 } $seconds
    [void](ById 'Record' $seconds)
    $file
}
# Разбор ролика. $more: '--area', 'x,y,w,h,RRGGBB', '--tone', '440', '--frame', '1.5,C:\файл.png'.
function Probe([string]$file, [string[]]$more = @()) {
    $text = & build\probe\media_probe.exe $file @more
    if (-not $text) { throw "media_probe не ответил: код $LASTEXITCODE" }
    $result = ($text -join '') | ConvertFrom-Json
    if (-not $result.ok) { throw "Ролик не читается: $($text -join '')" }
    $result
}

# ---- Звук: тон в устройстве вывода по умолчанию. Виртуальный кабель отдаёт его и в «микрофон» ----
$script:Tone = $null
function Start-Tone([int]$hz = 440) {
    Stop-Tone
    $rate = 48000; $count = $rate * 2  # целое число периодов: повтор без щелчка
    $stream = New-Object System.IO.MemoryStream
    $w = New-Object System.IO.BinaryWriter $stream
    $w.Write([Text.Encoding]::ASCII.GetBytes('RIFF')); $w.Write([int](36 + $count * 2)); $w.Write([Text.Encoding]::ASCII.GetBytes('WAVEfmt '))
    $w.Write([int]16); $w.Write([int16]1); $w.Write([int16]1); $w.Write([int]$rate); $w.Write([int]($rate * 2)); $w.Write([int16]2); $w.Write([int16]16)
    $w.Write([Text.Encoding]::ASCII.GetBytes('data')); $w.Write([int]($count * 2))
    for ($i = 0; $i -lt $count; $i++) { $w.Write([int16](12000 * [Math]::Sin(2 * [Math]::PI * $hz * $i / $rate))) }
    $w.Flush(); $stream.Position = 0
    $script:Tone = New-Object System.Media.SoundPlayer $stream
    $script:Tone.PlayLooping()
    Start-Sleep -Milliseconds 500
}
function Stop-Tone { if ($script:Tone) { $script:Tone.Stop(); $script:Tone.Dispose(); $script:Tone = $null } }

# ---- События Windows, которые на машине CI нельзя вызвать по-настоящему: то же сообщение окну программы ----
function Send-Host([uint32]$message, [int64]$wParam = 0, [int64]$lParam = 0) {
    $window = [Native]::FindHost('Shtrihkadr.Host')
    if ($window -eq [IntPtr]::Zero) { throw 'Нет служебного окна программы' }
    $answer = [Native]::Send($window, $message, [IntPtr]$wParam, [IntPtr]$lParam)
    Start-Sleep -Milliseconds 300
    $answer
}
function Send-Lock([bool]$locked) { [void](Send-Host 0x2B1 $(if ($locked) { 7 } else { 8 })) }    # WM_WTSSESSION_CHANGE
function Send-Sleep([bool]$asleep) { [void](Send-Host 0x218 $(if ($asleep) { 4 } else { 18 })) }   # WM_POWERBROADCAST

# Второе окно того же вида: чем перекрыть сцену. Закрывать через Kill.
function Start-Cover([string]$title = 'Посторонняя сцена', [int]$x = 240, [int]$y = 160) {
    $cover = Start-Process powershell -PassThru -ArgumentList '-NoProfile', '-WindowStyle', 'Hidden', '-ExecutionPolicy', 'Bypass',
        '-File', "$PSScriptRoot\test-window.ps1", '-Title', "`"$title`"", '-X', $x, '-Y', $y
    $owner = New-Object System.Windows.Automation.PropertyCondition $UIA::ProcessIdProperty, $cover.Id
    if (-not (WaitFor { $UIA::RootElement.FindFirst([System.Windows.Automation.TreeScope]::Children, $owner) } 30)) { throw 'Второе окно не появилось' }
    $cover
}

function Finish-Checks {
    Stop-Tone
    if (-not $scene.HasExited) { $scene.Kill() }
    if ($script:Data -and (Test-Path "$($script:Data)\logs")) { Copy-Item "$($script:Data)\logs" "$out\журнал" -Recurse -Force }
    [IO.File]::WriteAllLines("$out\отчёт.txt", [string[]]$script:Report)
    Write-Host "Проверок интерфейса: $(@($script:Report | Where-Object { $_ -notlike '==*' }).Count), со сбоями: $script:Failed"
    exit $script:Failed
}
