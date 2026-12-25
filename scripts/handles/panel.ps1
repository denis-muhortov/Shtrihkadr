# Серия panel: две ошибки 1.1.0. Язычок откреплённой панели обязан оставаться поверх развёрнутого окна, а подсказка —
# не закрывать вкладки выбора источника. Подключается точкой из check-handles.ps1. Клавиши уходят, только когда
# впереди тестовое окно сценария или сама программа.
Add-Type -TypeDefinition @'
using System; using System.Runtime.InteropServices;
public static class PanelWatch {
    [StructLayout(LayoutKind.Sequential)] struct Spot { public int X, Y; }
    [DllImport("user32.dll")] static extern IntPtr WindowFromPoint(Spot spot);
    [DllImport("user32.dll")] static extern int GetWindowLong(IntPtr window, int index);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr window, out uint process);
    public static bool Topmost(IntPtr window) { return (GetWindowLong(window, -20) & 8) != 0; }
    // Какому процессу Windows отдаст щелчок в этой точке.
    public static int OwnerAt(int x, int y) {
        Spot spot; spot.X = x; spot.Y = y; uint owner; GetWindowThreadProcessId(WindowFromPoint(spot), out owner); return (int)owner;
    }
}
'@

function Panel-Handle([string]$id) {
    $condition = New-Object System.Windows.Automation.PropertyCondition $UIA::AutomationIdProperty, $id
    foreach ($window in Roots) { if ($window.FindFirst($Descendants, $condition)) { return [IntPtr]$window.Current.NativeWindowHandle } }
    throw "Нет окна с элементом $id"
}
# Настоящее Ctrl+Alt+Space при активном тестовом окне: так ошибку и нашли.
function Fold-Panel([IntPtr]$sceneHandle, [string]$expected) {
    if (-not [Native]::Front($sceneHandle)) { throw 'Тестовое окно не стало активным, клавиши не отправлены' }
    [System.Windows.Forms.SendKeys]::SendWait('^% ')
    if (-not (ById $expected 5)) { throw "После Ctrl+Alt+Space нет элемента ${expected}: возможно, сочетание занято другой программой" }
    Start-Sleep -Milliseconds 500  # само движение до 180 мс
    if ($expected -eq 'Expand') { $script:KeptFocus += [Native]::GetForegroundWindow() -eq $sceneHandle }
}
# Какие вкладки выбора источника закрыты подсказкой прямо сейчас.
function Covered-Tabs($tip) {
    $box = $tip.Current.BoundingRectangle
    foreach ($id in 'SourceTabScreen', 'SourceTabWindow', 'SourceTabRegion') { if ($box.IntersectsWith((ById $id 2).Current.BoundingRectangle)) { $id } }
}
function Test-Tab([IntPtr]$sceneHandle, $sceneElement) {
    [void][Native]::Front($sceneHandle); Start-Sleep -Milliseconds 200
    $box = (ById 'Expand' 5).Current.BoundingRectangle; $x = [int]($box.X + $box.Width / 2); $y = [int]($box.Y + $box.Height / 2)
    if (-not $sceneElement.Current.BoundingRectangle.Contains($x, $y)) { throw 'Развёрнутое тестовое окно не под язычком: проверка ничего не показала бы' }
    [PanelWatch]::Topmost((Panel-Handle 'Expand')) -and [PanelWatch]::OwnerAt($x, $y) -eq $script:App.Id
}
function Own-Keys([string]$keys) {
    if ([OwnWindow]::Owner([Native]::GetForegroundWindow()) -ne $script:App.Id) { throw 'Впереди чужое окно, клавиши не отправлены' }
    [System.Windows.Forms.SendKeys]::SendWait($keys)
}

function Run-Panel([string]$name) {
    $title = New-Object System.Windows.Automation.PropertyCondition $UIA::NameProperty, $sceneName
    $sceneElement = WaitFor { $UIA::RootElement.FindFirst([System.Windows.Automation.TreeScope]::Children, $title) } 10
    if (-not $sceneElement) { throw 'Тестового окна нет' }
    $sceneHandle = [IntPtr]$sceneElement.Current.NativeWindowHandle; $view = $sceneElement.GetCurrentPattern([System.Windows.Automation.WindowPattern]::Pattern)
    $view.SetWindowVisualState([System.Windows.Automation.WindowVisualState]::Maximized); Start-Sleep -Milliseconds 700
    try {
        Check "${name}: после запуска язычок откреплённой панели поверх развёрнутого окна" (Test-Tab $sceneHandle $sceneElement)
        $seen = @(); $loose = @(); $script:KeptFocus = @()
        for ($i = 1; $i -le 10; $i++) {
            Fold-Panel $sceneHandle 'Source'; $loose += -not [PanelWatch]::Topmost((Panel-Handle 'Source'))
            Fold-Panel $sceneHandle 'Expand'; $seen += Test-Tab $sceneHandle $sceneElement
        }
        Check "${name}: после каждого из 10 сворачиваний язычок виден и принимает щелчок" ($seen -notcontains $false) "по порядку: $($seen -join ' ')"
        Check "${name}: раскрытая откреплённая панель не держится поверх окон" ($loose -notcontains $false) "по порядку: $($loose -join ' ')"

        Check "${name}: сворачивание не забирает ввод у активного окна" ($script:KeptFocus -notcontains $false) "по порядку: $($script:KeptFocus -join ' ')"

        Fold-Panel $sceneHandle 'Source'; Start-Sleep -Milliseconds 900; $tip = Tip-Window
        Check "${name}: раскрытие сочетанием само подсказку не вызывает" (-not $tip) "$(if ($tip) { $tip.Current.Name })"
        Own-Keys '{TAB}'; $tip = WaitFor { Tip-Window } 3
        Check "${name}: переход клавишей Tab подсказку показывает" ([bool]$tip) "$(if ($tip) { $tip.Current.Name })"

        # Фокус на язычок ставит программа, а его подсказка видимого текста не повторяет: молчать она должна из-за фокуса.
        if (-not (Use-Element (ById 'Collapse' 5)) -or -not (ById 'Expand' 5)) { throw 'Панель не свернулась кнопкой' }
        Start-Sleep -Milliseconds 1200; $tip = Tip-Window
        Check "${name}: язычок после кнопки «Свернуть» сам подсказку не показывает" (-not $tip) "$(if ($tip) { $tip.Current.Name })"
        Fold-Panel $sceneHandle 'Source'

        $states = @(); [void](Use-Element (ById 'More'))
        foreach ($k in 1..4) {
            if (-not (Use-Element (ById 'MorePin' 5))) { throw 'Нет пункта «Панель поверх окон»' }
            Start-Sleep -Milliseconds 400; $states += [PanelWatch]::Topmost((Panel-Handle 'Source'))
        }
        [void](Use-Element (ById 'More')); Start-Sleep -Milliseconds 400
        Check "${name}: «Панель поверх окон» закрепляет и открепляет каждый раз" (($states -join ' ') -eq 'True False True False') ($states -join ' ')

        Fold-Panel $sceneHandle 'Expand'; Fold-Panel $sceneHandle 'Source'
        [void](Use-Element (ById 'Source')); if (-not (ById 'SourceTabScreen' 5)) { throw 'Выбор источника не открылся' }
        Start-Sleep -Milliseconds 900; $over = @(); $texts = @()
        foreach ($keys in '', '{TAB}', '+{TAB}', '{DOWN}', '{UP}') {
            if ($keys) { Own-Keys $keys; Start-Sleep -Milliseconds 900 }
            $tip = Tip-Window; if (-not $tip) { continue }
            $texts += $tip.Current.Name; $over += @(Covered-Tabs $tip | ForEach-Object { "$($keys): $_" })
        }
        # Вкладка «Окно»: поиск, «Обновить список окон», строки. Их подсказки — чужие заголовки, в отчёт они не идут.
        [void](Use-Element (ById 'SourceTabWindow')); if (-not (ById 'SourceRefresh' 5)) { throw 'Вкладка «Окно» не открылась' }
        foreach ($k in 1..4) {
            Own-Keys '{TAB}'; Start-Sleep -Milliseconds 900; $tip = Tip-Window
            if ($tip) { $over += @(Covered-Tabs $tip | ForEach-Object { "«Окно», Tab ${k}: $_" }) }
        }
        Check "${name}: подсказка не закрывает вкладки выбора источника" ($over.Count -eq 0) "перекрытия: $(if ($over) { $over -join ', ' } else { 'нет' }); показаны подсказки: $(if ($texts) { $texts -join ' | ' } else { 'никакие' })"
        [void](Use-Element (ById 'SourceDone' 2))
        $order = @(Journal-Lines | Where-Object { $_ -like '*window.order*' } | ForEach-Object { ($_ -replace '^\S+ \S+ ').Trim() } | Group-Object | ForEach-Object { "$($_.Name) ×$($_.Count)" })
        $script:Report += "${name}: строки window.order в журнале: $(if ($order) { $order -join '; ' } else { 'нет' })"; Write-Host $script:Report[-1]
    } finally { $view.SetWindowVisualState([System.Windows.Automation.WindowVisualState]::Normal) }
}
