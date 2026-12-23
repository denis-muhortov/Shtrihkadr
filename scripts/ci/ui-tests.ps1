# Проверка собранного приложения через UI Automation. Только для одноразовой машины CI:
# сценарий двигает мышь, нажимает клавиши и записывает рабочий стол. Источник — искусственная сцена.
# Отчёт и снимки: artifacts\ui.
param([string[]]$Only = @())
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\ui-lib.ps1"

$scene = Start-Process powershell -PassThru -WindowStyle Hidden -ArgumentList '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "$PSScriptRoot\test-window.ps1"
function SceneTitle { $scene.Refresh(); $scene.MainWindowTitle }
[void](WaitFor { (SceneTitle) -like 'Тестовая сцена*' } 20)

function Section([string]$name, [scriptblock]$body) {
    if ($Only -and $name -notin $Only) { return }
    Write-Host "== $name"
    $script:Report += "== $name"
    try { & $body } catch {
        Check "$name выполняется до конца" $false "$($_.Exception.Message) $($_.InvocationInfo.PositionMessage -replace '\s+', ' ')"
        Shot "сбой-$($script:Failed)"
        Tree "сбой-$($script:Failed)"
    }
    if ($script:App -and $script:App.HasExited) { Check "$name без аварийного завершения" $false "код $($script:App.ExitCode)" }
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
    $window = $UIA::FromHandle($scene.MainWindowHandle)
    $condition = New-Object System.Windows.Automation.PropertyCondition $UIA::NameProperty, $name
    $window.FindFirst($Descendants, $condition)
}
function Scene-Rect { $UIA::FromHandle($scene.MainWindowHandle).Current.BoundingRectangle }
# Настоящий щелчок мышью по кнопке сцены, а не вызов через UI Automation.
function Click-Button {
    $r = (Scene-Element 'Кнопка сцены').Current.BoundingRectangle
    [void][Native]::SetCursorPos($r.X + $r.Width / 2, $r.Y + $r.Height / 2); Start-Sleep -Milliseconds 100
    [Native]::Press(); Start-Sleep -Milliseconds 50; [Native]::Release(); Start-Sleep -Milliseconds 300
}

# Строка списка по идентификатору и части имени.
function Search-Like([string]$id, [string]$name) {
    $condition = New-Object System.Windows.Automation.PropertyCondition $UIA::AutomationIdProperty, $id
    foreach ($root in Roots) {
        foreach ($e in $root.FindAll($Descendants, $condition)) { if ($e.Current.Name -like $name) { return $e } }
    }
}
$SettingsPages = 'General', 'Storage', 'Recording', 'Audio', 'Shots', 'Look', 'Keys', 'Data' | ForEach-Object { "SettingsNav$_" }

function Pick-Scene {
    Press-Id 'Source'
    Press-Id 'SourceTabWindow'
    $row = WaitFor { Search-Like 'SourceWindow' '*Тестовая сцена*' } 10
    Check 'Окно сцены есть в списке источников' ([bool]$row)
    [void](Use-Element $row)
    Start-Sleep -Milliseconds 500
    Keys '{ESC}'
}

# Плашка на коде сцены: в ролике и снимке код не должен читаться. Проверяется цвет плашки в центре.
function Mask-Scenario([string]$theme) {
    Press-Id 'More'; Press-Id 'MoreMasks'
    $canvas = ById 'MaskCanvas' 10
    Check 'Редактор масок открылся' ([bool]$canvas)
    if (-not $canvas) { return }
    # Кадр вписан в холст с сохранением пропорций и стоит по центру.
    $c = $canvas.Current.BoundingRectangle
    $r = Scene-Rect
    $k = [Math]::Min($c.Width / $r.Width, $c.Height / $r.Height)
    $x = $c.X + ($c.Width - $r.Width * $k) / 2
    $y = $c.Y + ($c.Height - $r.Height * $k) / 2
    Drag ($x + $r.Width * $k * 0.03) ($y + $r.Height * $k * 0.48) ($x + $r.Width * $k * 0.52) ($y + $r.Height * $k * 0.67)
    Shot "$theme-30-маски"; Tree "$theme-30-маски"
    Press-Id 'MaskApply'
    $count = (Pictures).Count
    Press-Id 'Record'
    Check 'Запись с маской началась' ([bool](ById 'Stop' 10))
    Start-Sleep 1
    Press-Id 'Camera'
    Check 'Снимок с маской сохранён' ([bool](WaitFor { (Pictures).Count -gt $count } 8))
    Press-Id 'Stop'
    [void](ById 'Record' 20)
    $picture = (Pictures | Sort-Object LastWriteTime)[-1]
    $bitmap = New-Object System.Drawing.Bitmap $picture.FullName
    $pixel = $bitmap.GetPixel([int]($bitmap.Width * 0.25), [int]($bitmap.Height * 0.57))
    Check 'Код под плашкой закрыт' ($pixel.R -eq 0x1C -and $pixel.G -eq 0x2B -and $pixel.B -eq 0x2A) "$pixel"
    $bitmap.Dispose()
    Copy-Item $picture.FullName "$out\$theme-снимок-с-маской.png"
    Press-Id 'More'; Press-Id 'MoreRemoveMasks'
}

# Горячие клавиши работают без панели в фокусе.
function Hotkey-Scenario {
    Keys '^% '
    Check 'Ctrl+Alt+Space скрывает панель' ([bool](WaitFor { -not (ById 'Record' 0.2) } 5))
    Keys '^% '
    Check 'Ctrl+Alt+Space возвращает панель' ([bool](ById 'Record' 5))
    Keys '^%r'
    Check 'Ctrl+Alt+R начинает запись' ([bool](ById 'Stop' 10))
    Start-Sleep 1
    Keys '^%p'
    Check 'Ctrl+Alt+P ставит паузу' ([bool](ById 'Resume' 5))
    Keys '^%s'
    Check 'Ctrl+Alt+S сохраняет запись' ([bool](ById 'Record' 20))
}

# Обычный режим: все окна программы исключены из захвата, на снимке рабочего стола их нет.
function Protection-Scenario {
    Start-App 'light' $false
    [void](ById 'Record' 10)
    Press-Id 'More'; Start-Sleep -Milliseconds 300
    $open = [Native]::Affinity($script:App.Id)
    $bad = @($open | Where-Object { $_ -notlike '*=11' })
    Check 'Все видимые окна исключены из захвата' ($open.Count -gt 0 -and $bad.Count -eq 0) ($open -join ', ')
    Shot '40-защита-окон'
    Keys '{ESC}'
    Stop-App
    Check 'Программа закрылась по --quit' $script:App.HasExited
}

function Tour([string]$theme) {
    $clock = [Diagnostics.Stopwatch]::StartNew()
    Start-App $theme $true
    $record = ById 'Record' 10
    Check "Панель появилась за $([int]$clock.ElapsedMilliseconds) мс" ([bool]$record) 'цель 2000 мс на контрольном ПК'
    Shot "$theme-01-панель"
    Tree "$theme-01-панель"

    Press-Id 'More'; Shot "$theme-02-ещё"; Keys '{ESC}'
    Press-Id 'CameraModes'; Shot "$theme-03-снимки"; Keys '{ESC}'
    Press-Id 'Source'; Start-Sleep 1; Shot "$theme-04-источник"; Tree "$theme-04-источник"; Keys '{ESC}'
    Pick-Scene
    Shot "$theme-05-окно-выбрано"
}

function Record-Scenario([string]$theme) {
    $before = (Videos).Count
    Press-Id 'Record'
    Check 'Запись началась' ([bool](ById 'Stop' 10))
    $mark = Get-Date
    Start-Sleep -Milliseconds 1500
    Shot "$theme-10-запись"
    Press-Id 'Draw'
    Shot "$theme-11-палитра"
    Tree "$theme-11-палитра"
    $r = Scene-Rect
    Press-Id 'InkArrow'; Drag ($r.X + 300) ($r.Y + 560) ($r.X + 560) ($r.Y + 420)
    Press-Id 'InkEllipse'; Drag ($r.X + 620) ($r.Y + 380) ($r.X + 980) ($r.Y + 480)
    Press-Id 'InkLine'; Drag ($r.X + 60) ($r.Y + 610) ($r.X + 600) ($r.Y + 610)
    Shot "$theme-12-рисунок"
    Press-Id 'InkUndo'
    $clicksBefore = SceneTitle
    Click-Button
    Check 'Щелчок при рисовании не дошёл до программы' ((SceneTitle) -eq $clicksBefore)
    Keys '{ESC}'
    Click-Button
    Check 'После Esc щелчок сработал один раз' ((SceneTitle) -eq 'Тестовая сцена 1') (SceneTitle)
    Press-Id 'Camera'
    Check 'Снимок во время записи сохранён' ([bool](WaitFor { (Pictures).Count -ge 1 } 8))
    Shot "$theme-13-снимок-при-записи"
    $live = ((Get-Date) - $mark).TotalSeconds
    Press-Id 'Pause'
    Check 'Пауза видна' ([bool](ById 'Resume' 5))
    Shot "$theme-14-пауза"
    Start-Sleep -Seconds 4
    Press-Id 'Resume'
    $mark = Get-Date
    Check 'Запись продолжена' ([bool](ById 'Pause' 5))
    Start-Sleep -Seconds 2
    $live += ((Get-Date) - $mark).TotalSeconds
    Press-Id 'Stop'
    Check 'Ролик сохранён' ([bool](WaitFor { (Videos).Count -gt $before } 20))
    Check 'Панель вернулась в готовность' ([bool](ById 'Record' 10))
    Shot "$theme-15-результат"
    $video = (Videos | Sort-Object LastWriteTime)[-1]
    $length = Duration $video.FullName
    Check 'Пауза вырезана из ролика' ([Math]::Abs($length - $live) -lt 1.2) ('файл {0:n2} с, живое время {1:n2} с' -f $length, $live)
    Copy-Item $video.FullName "$out\$theme-ролик.mp4"
}

function Windows-Tour([string]$theme) {
    foreach ($page in @{ id = 'MoreHistory'; name = 'история' }, @{ id = 'MoreSettings'; name = 'настройки' }, @{ id = 'MoreHelp'; name = 'справка' }) {
        Press-Id 'More'; Press-Id $page.id; Start-Sleep 1
        Shot "$theme-20-$($page.name)"; Tree "$theme-20-$($page.name)"
        if ($page.id -eq 'MoreSettings') {
            foreach ($section in $SettingsPages) { Press-Id $section; Shot "$theme-21-$section" }
        }
        $unnamed = @(Unnamed)
        Check "Все элементы с фокусом названы: $($page.name)" ($unnamed.Count -eq 0) ($unnamed -join '; ')
        Close-Window
    }
}

Section 'Светлая тема: панель и меню' { Tour 'light' }
Section 'Светлая тема: запись, рисование, пауза' { Record-Scenario 'light' }
Section 'Маски' { Mask-Scenario 'light' }
Section 'Светлая тема: окна' { Windows-Tour 'light' }
Section 'Горячие клавиши' { Hotkey-Scenario }
Section 'Закрытие' { Stop-App; Check 'Программа закрылась по --quit' $script:App.HasExited }
Section 'Тёмная тема: панель и меню' { Tour 'dark' }
Section 'Тёмная тема: запись, рисование, пауза' { Record-Scenario 'dark' }
Section 'Тёмная тема: окна' { Windows-Tour 'dark' }
Section 'Закрытие тёмной темы' { Stop-App }
Section 'Защита окон от захвата' { Protection-Scenario }

if (-not $scene.HasExited) { $scene.Kill() }
if ($script:Data -and (Test-Path "$($script:Data)\logs")) { Copy-Item "$($script:Data)\logs" "$out\журнал" -Recurse -Force }
[IO.File]::WriteAllLines("$pwd\artifacts\ui\отчёт.txt", [string[]]$script:Report)
Write-Host "Проверок интерфейса: $(@($script:Report | Where-Object { $_ -notlike '==*' }).Count), со сбоями: $script:Failed"
exit $script:Failed
