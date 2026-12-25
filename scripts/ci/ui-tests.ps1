# Проверка собранного приложения через UI Automation. Только для одноразовой машины CI:
# сценарий двигает мышь, нажимает клавиши и записывает рабочий стол. Источник — искусственная сцена.
# Отчёт и снимки: artifacts\ui.
param([string[]]$Only = @())
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\ui-lib.ps1"
. "$PSScriptRoot\ui-scene.ps1"
$SettingsPages = 'General', 'Storage', 'Recording', 'Audio', 'Shots', 'Look', 'Keys', 'Data' | ForEach-Object { "SettingsNav$_" }

# Плашка на коде сцены: в ролике и снимке код не должен читаться. Проверяется цвет плашки в центре.
function Mask-Scenario([string]$theme) {
    Draw-Mask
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
    Check 'Снятие масок спрашивает подтверждение' ([bool](ById 'Masks' 1))
    Press-Name 'Снять маски'
    Check 'Маски сняты по ответу' ([bool](WaitFor { -not (ById 'Masks' 0.2) } 5))
}

# Ничего открытого не попадает в ролик и ничего снятого не пропадает без вопроса.
function Safety-Scenario {
    Start-App 'light' $true '' @{ shots = @{ reviewBeforeSave = $true } }
    [void](ById 'Record' 10)
    Pick-Scene

    Draw-Mask
    Keys '^%r'
    Check 'Запись не начинается, пока маски не применены' (-not (ById 'Stop' 3))
    Check 'Черновик масок остался открыт' ([bool](ById 'MaskCanvas' 1))
    Shot '50-черновик-масок'; $u = @(Unnamed)
    Check 'Все элементы с фокусом названы: редактор масок' ($u.Count -eq 0) ($u -join '; ')
    Press-Id 'MaskApply'
    Check 'Щит показывает маску до старта' ([bool](ById 'Masks' 3))
    Press-Id 'Source'; Press-Id 'SourceTabScreen'
    [void](Use-Element (ById 'SourceMonitor1' 5)); Start-Sleep -Milliseconds 500; Keys '{ESC}'
    Check 'О снятых масках сказано' ((Card-Title 'masks') -like '*Маски сняты')
    Shot '51-маски-сняты'
    Pick-Scene

    $before = (Pictures).Count
    Press-Id 'Record'
    [void](ById 'Stop' 10)
    Start-Sleep 1
    Press-Id 'Camera'; Start-Sleep 1; Press-Id 'Camera'; Start-Sleep 1
    Check 'Оба снимка ждут проверки' ((Card-Title 'review') -like '*Проверьте 2 снимка')
    Check 'До проверки файлов нет' ((Pictures).Count -eq $before)
    Press-Name 'Проверить'
    Check 'Редактор снимка открылся' ([bool](ById 'ShotCanvas' 8))

    [Native]::Minimize([IntPtr]$sceneWindow.Current.NativeWindowHandle)
    Check 'Свёрнутое окно ставит запись на паузу' ([bool](ById 'Attention' 5))
    [Native]::Restore([IntPtr]$sceneWindow.Current.NativeWindowHandle)
    Check 'После возврата окна показан кадр' ([bool](ById 'FrameCheckImage' 8))
    Shot '52-проверка-кадра'; Tree '52-проверка-кадра'; $u = @(Unnamed)
    Check 'Все элементы с фокусом названы: проверка кадра' ($u.Count -eq 0) ($u -join '; ')
    Press-Id 'FrameCheckResume'
    Check 'Запись продолжена из проверки кадра' ([bool](ById 'Pause' 5))

    Press-Id 'Stop'
    [void](ById 'Record' 20)
    Check 'Остановка записи не закрыла снимок' ([bool](ById 'ShotCanvas' 2))
    Shot '53-снимок-после-стопа'
    $reviewed = ById 'ShotReviewed' 1
    if ($reviewed) { [void](Use-Element $reviewed) }
    Press-Id 'ShotSave'
    Check 'Проверенный снимок сохранён' ([bool](WaitFor { (Pictures).Count -eq $before + 1 } 8))

    Press-Id 'More'; Press-Id 'MoreExit'
    Check 'Выход спрашивает о несохранённом снимке' ((Card-Title 'exit') -like '*Есть несохранённые снимки')
    Check 'Программа ждёт ответа' (-not $script:App.HasExited)
    Shot '54-выход'
    Press-Name 'Выйти без сохранения'
    Check 'Программа закрылась по ответу' ($script:App.WaitForExit(10000))
}

# Горячие клавиши работают без панели в фокусе.
function Hotkey-Scenario {
    Keys '^% '
    Check 'Ctrl+Alt+Space сворачивает панель в язычок' ([bool](ById 'Expand' 5) -and -not (ById 'Record' 0.2))
    Keys '^% '
    Check 'Ctrl+Alt+Space разворачивает панель' ([bool](ById 'Record' 5) -and -not (ById 'Expand' 0.2))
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
    Pick-Scene
    Check 'Вокруг источника стоит рамка' ([bool](WaitFor { (Frame-Strips)[0] -eq 4 } 5)) "полос $((Frame-Strips)[0])"
    Press-Id 'More'; Start-Sleep -Milliseconds 300
    $open = [Native]::Affinity($script:App.Id)
    $bad = @($open | Where-Object { $_ -notlike '*=11' })
    Check 'Среди видимых окон есть меню и рамка' (@($open -like 'Shtrihkadr.Plain=*').Count -eq 4 -and [bool](ById 'MoreSettings' 2)) ($open -join ', ')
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
    $more = ById 'More' 2; $m = $more.Current.BoundingRectangle
    [void][Native]::SetCursorPos($m.X + $m.Width / 2, $m.Y + $m.Height / 2); [Native]::Press(); Start-Sleep -Milliseconds 30; [Native]::Release()
    $menu = ById 'MoreSettings' 2; $answered = [int]((Get-Date) - $script:App.StartTime).TotalMilliseconds
    Check "Панель ответила на щелчок через $answered мс после начала процесса" ([bool]$menu -and $answered -le 2000) 'предварительно: не контрольный ПК'
    Keys '{ESC}'; [void][Native]::SetCursorPos(5, 1000); Start-Sleep -Milliseconds 300
    Shot "$theme-01-панель"
    Tree "$theme-01-панель"

    Press-Id 'More'; Shot "$theme-02-ещё"; Keys '{ESC}'
    Press-Id 'CameraModes'; Shot "$theme-03-снимки"; Keys '{ESC}'
    Press-Id 'Source'; Start-Sleep 1; Shot "$theme-04-источник"; Tree "$theme-04-источник"
    $framed = [Native]::Framed($script:App.Id)
    Check 'У панели и карточек нет системной рамки' ($framed.Count -eq 0) ($framed -join '; ')
    Keys '{ESC}'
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
    $clicksBefore = SceneClicks
    Click-Button
    Check 'Щелчок при рисовании не дошёл до программы' ((SceneClicks) -eq $clicksBefore)
    Keys '{ESC}'
    Click-Button
    Check 'После Esc щелчок сработал один раз' ((SceneClicks) -eq $clicksBefore + 1) (SceneTitle)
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
        Check "Карточка результата не закрывает окно: $($page.name)" (-not (ById 'CardTitle-saved' 0.3))
        if ($page.id -eq 'MoreSettings') {
            foreach ($section in $SettingsPages) {
                Press-Id $section; Shot "$theme-21-$section"; $u = @(Unnamed)
                Check "Все элементы с фокусом названы: $section" ($u.Count -eq 0) ($u -join '; ')
            }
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
Section 'Сохранность снимков и масок' { Safety-Scenario }
Section 'Защита окон от захвата' { Protection-Scenario }

Finish-Checks
