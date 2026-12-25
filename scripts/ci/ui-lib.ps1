# Помощники проверки интерфейса через UI Automation. Подключается из ui-tests.ps1 и ui-acceptance.ps1.
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes, System.Windows.Forms, System.Drawing
Add-Type -ReferencedAssemblies System.Drawing @'
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
public static class Native {
    delegate bool EnumProc(IntPtr window, IntPtr data);
    [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc callback, IntPtr data);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr window, out uint process);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr window);
    [DllImport("user32.dll")] static extern bool GetWindowDisplayAffinity(IntPtr window, out uint affinity);
    [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
    [DllImport("user32.dll")] static extern void mouse_event(uint flags, int x, int y, int data, UIntPtr extra);
    [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
    [DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(IntPtr context);
    [DllImport("user32.dll")] public static extern IntPtr SetThreadDpiAwarenessContext(IntPtr context);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetClassName(IntPtr window, System.Text.StringBuilder text, int size);
    [DllImport("user32.dll")] static extern bool ShowWindow(IntPtr window, int command);
    [StructLayout(LayoutKind.Sequential)] struct Box { public int L, T, R, B; }
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr window, out Box box);
    [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr window, out Box box);
    [DllImport("user32.dll")] static extern int GetWindowLong(IntPtr window, int index);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern IntPtr FindWindow(string name, string title);
    [DllImport("user32.dll")] static extern bool SetForegroundWindow(IntPtr window);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr window, IntPtr process);
    [DllImport("kernel32.dll")] static extern uint GetCurrentThreadId();
    [DllImport("user32.dll")] static extern bool AttachThreadInput(uint from, uint to, bool attach);
    // Активировать окно. Windows разрешает это только потоку, который делит ввод с активным окном.
    public static bool Front(IntPtr window) {
        uint mine = GetCurrentThreadId(), front = GetWindowThreadProcessId(GetForegroundWindow(), IntPtr.Zero);
        bool joined = front != 0 && front != mine && AttachThreadInput(mine, front, true);
        SetForegroundWindow(window);
        if (joined) AttachThreadInput(mine, front, false);
        for (int i = 0; i < 40 && GetForegroundWindow() != window; i++) System.Threading.Thread.Sleep(25);
        return GetForegroundWindow() == window;
    }
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    static extern IntPtr SendMessageTimeout(IntPtr window, uint message, IntPtr w, IntPtr l, uint flags, uint wait, out IntPtr answer);
    [DllImport("user32.dll")] static extern bool SetWindowPos(IntPtr window, IntPtr after, int x, int y, int w, int h, uint flags);
    public static IntPtr FindHost(string name) { return FindWindow(name, null); }
    public static long Send(IntPtr window, uint message, IntPtr w, IntPtr l) {
        IntPtr answer;
        return SendMessageTimeout(window, message, w, l, 2, 10000, out answer) == IntPtr.Zero ? -1 : answer.ToInt64();
    }
    // Место и размер окна; нулевой размер оставляет прежний. Порядок окон не меняется.
    public static void Place(IntPtr window, int x, int y, int w, int h) {
        SetWindowPos(window, IntPtr.Zero, x, y, w, h, (uint)(0x14 | (w == 0 ? 1 : 0)));
    }
    public static void Minimize(IntPtr window) { ShowWindow(window, 6); }
    public static void Restore(IntPtr window) { ShowWindow(window, 9); }
    // Наведение: программа узнаёт о нём из ввода мыши, одного SetCursorPos машине без мыши мало.
    public static void Hover(int x, int y) {
        SetCursorPos(x - 3, y); mouse_event(1, 2, 0, 0, UIntPtr.Zero); System.Threading.Thread.Sleep(30); mouse_event(1, 1, 0, 0, UIntPtr.Zero);
    }
    public static void Press() { mouse_event(2, 0, 0, 0, UIntPtr.Zero); }
    public static void Release() { mouse_event(4, 0, 0, 0, UIntPtr.Zero); }
    // Панель и карточки (WS_EX_TOOLWINDOW), у которых рамка Windows отняла место у содержимого.
    public static List<string> Framed(int process) {
        var result = new List<string>();
        EnumWindows((w, d) => {
            uint owner; GetWindowThreadProcessId(w, out owner);
            if (owner != process || !IsWindowVisible(w) || (GetWindowLong(w, -20) & 0x80) == 0) return true;
            Box outer, inner; GetWindowRect(w, out outer); GetClientRect(w, out inner);
            int x = outer.R - outer.L - inner.R, y = outer.B - outer.T - inner.B;
            if (x != 0 || y != 0) result.Add(outer.L + "," + outer.T + ": " + x + "x" + y);
            return true;
        }, IntPtr.Zero);
        return result;
    }
    // Видимые окна процесса этого класса: сколько их и общий прямоугольник (слева, сверху, справа, снизу).
    public static int[] Around(int process, string className) {
        var all = new int[] { 0, int.MaxValue, int.MaxValue, int.MinValue, int.MinValue };
        EnumWindows((w, d) => {
            uint owner; GetWindowThreadProcessId(w, out owner);
            if (owner != process || !IsWindowVisible(w)) return true;
            var name = new System.Text.StringBuilder(128); GetClassName(w, name, 128);
            if (name.ToString() != className) return true;
            Box box; GetWindowRect(w, out box);
            all[0]++;
            all[1] = Math.Min(all[1], box.L); all[2] = Math.Min(all[2], box.T);
            all[3] = Math.Max(all[3], box.R); all[4] = Math.Max(all[4], box.B);
            return true;
        }, IntPtr.Zero);
        return all;
    }
    // Видимые окна процесса и признак исключения из захвата (0x11).
    public static List<string> Affinity(int process) {
        var result = new List<string>();
        EnumWindows((w, d) => {
            uint owner; GetWindowThreadProcessId(w, out owner);
            if (owner != process || !IsWindowVisible(w)) return true;
            uint affinity; GetWindowDisplayAffinity(w, out affinity);
            var name = new System.Text.StringBuilder(128); GetClassName(w, name, 128);
            result.Add(name + "=" + affinity.ToString("X"));
            return true;
        }, IntPtr.Zero);
        return result;
    }
}
'@
# Масштаб каждого монитора (-4): координаты остаются физическими и при 150 %. Режим powershell мог быть уже
# объявлен, поэтому он задаётся и потоку, в котором идут сценарии.
if (-not [Native]::SetProcessDpiAwarenessContext([IntPtr](-4))) { [void][Native]::SetProcessDPIAware() }
[void][Native]::SetThreadDpiAwarenessContext([IntPtr](-4))
$script:Failed = 0
$script:Report = @()
$UIA = [System.Windows.Automation.AutomationElement]
$Descendants = [System.Windows.Automation.TreeScope]::Descendants
$out = New-Item -ItemType Directory -Force artifacts\ui

function Check([string]$name, [bool]$ok, [string]$detail = '') {
    $line = '{0}  {1}{2}' -f $(if ($ok) { 'ОК  ' } else { 'СБОЙ' }), $name, $(if ($detail) { "  ($detail)" } else { '' })
    Write-Host $line
    $script:Report += $line
    if (-not $ok) { $script:Failed++ }
}
# То, чего машина показать не может: не сбой программы, но и не пройденная проверка.
function Unchecked([string]$name, [string]$why) {
    $line = "НЕ ПРОВЕРЕНО  $name  ($why)"
    Write-Host $line
    $script:Report += $line
}
# Блок видит переменные вызвавшей функции через область WaitFor, поэтому имена здесь свои.
function WaitFor([scriptblock]$waitProbe, [double]$waitSeconds = 8) {
    $waitUntil = (Get-Date).AddSeconds($waitSeconds)
    do { $waitValue = & $waitProbe; if ($waitValue) { return $waitValue }; Start-Sleep -Milliseconds 100 } while ((Get-Date) -lt $waitUntil)
    return $null
}
# Окна программы, включая меню и подсказки в отдельных окнах.
function Roots {
    if (-not $script:App) { return }
    $mine = New-Object System.Windows.Automation.PropertyCondition $UIA::ProcessIdProperty, $script:App.Id
    $UIA::RootElement.FindAll([System.Windows.Automation.TreeScope]::Children, $mine)
}
# Подсказка — своё окно верхнего уровня, его имя равно тексту подсказки.
function Tip-Window { Roots | Where-Object { $_.Current.ClassName -eq 'Shtrihkadr.Tip' -and -not $_.Current.IsOffscreen } | Select-Object -First 1 }
# Полосы рамки вокруг источника: [0] — сколько видно, дальше общий прямоугольник.
function Frame-Strips { [Native]::Around($script:App.Id, 'Shtrihkadr.Plain') }
function Search([System.Windows.Automation.Condition]$condition) {
    foreach ($root in Roots) {
        try { $found = $root.FindFirst($Descendants, $condition) } catch { $found = $null }
        if ($found -and -not $found.Current.IsOffscreen) { return $found }
    }
}
function ById([string]$id, [double]$seconds = 6) {
    $condition = New-Object System.Windows.Automation.PropertyCondition $UIA::AutomationIdProperty, $id
    WaitFor { Search $condition } $seconds
}
function ByName([string]$name, [double]$seconds = 6) {
    $condition = New-Object System.Windows.Automation.PropertyCondition $UIA::NameProperty, $name
    WaitFor { Search $condition } $seconds
}
function Use-Element($element) {
    if (-not $element) { return $false }
    $pattern = $null
    foreach ($kind in [System.Windows.Automation.InvokePattern]::Pattern, [System.Windows.Automation.TogglePattern]::Pattern,
                      [System.Windows.Automation.SelectionItemPattern]::Pattern, [System.Windows.Automation.ExpandCollapsePattern]::Pattern) {
        if ($element.TryGetCurrentPattern($kind, [ref]$pattern)) {
            if ($pattern -is [System.Windows.Automation.InvokePattern]) { $pattern.Invoke() }
            elseif ($pattern -is [System.Windows.Automation.TogglePattern]) { $pattern.Toggle() }
            elseif ($pattern -is [System.Windows.Automation.SelectionItemPattern]) { $pattern.Select() }
            else { $pattern.Expand() }
            return $true
        }
    }
    return $false
}
function Press-Id([string]$id) {
    $ok = Use-Element (ById $id)
    if (-not $ok) { Check "Кнопка $id нажимается" $false }
    Start-Sleep -Milliseconds 350
}
function Press-Name([string]$name) {
    $ok = Use-Element (ByName $name)
    if (-not $ok) { Check "Пункт «$name» нажимается" $false }
    Start-Sleep -Milliseconds 350
}
function Shot([string]$name) {
    Start-Sleep -Milliseconds 400
    $b = [System.Windows.Forms.SystemInformation]::VirtualScreen
    $bitmap = New-Object System.Drawing.Bitmap $b.Width, $b.Height
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    $graphics.CopyFromScreen($b.Location, [System.Drawing.Point]::Empty, $b.Size)
    $bitmap.Save("$out\$name.png")
    $graphics.Dispose(); $bitmap.Dispose()
}
function Drag([int]$x1, [int]$y1, [int]$x2, [int]$y2) {
    [void][Native]::SetCursorPos($x1, $y1); Start-Sleep -Milliseconds 80
    [Native]::Press(); Start-Sleep -Milliseconds 60
    for ($i = 1; $i -le 12; $i++) {
        [void][Native]::SetCursorPos($x1 + ($x2 - $x1) * $i / 12, $y1 + ($y2 - $y1) * $i / 12); Start-Sleep -Milliseconds 20
    }
    [Native]::Release(); Start-Sleep -Milliseconds 200
}
# Сделать окно активным: SetFocus из UI Automation окна WinForms не принимают.
function Front-Window($element) {
    if (-not $element) { throw 'Нет окна, которое надо активировать' }
    if (-not [Native]::Front([IntPtr]$element.Current.NativeWindowHandle)) { Write-Host "Окно «$($element.Current.Name)» не стало активным" }
}
function Keys([string]$keys) { [System.Windows.Forms.SendKeys]::SendWait($keys); Start-Sleep -Milliseconds 300 }
# Дерево доступности: имена и идентификаторы всего, что можно нажать.
function Tree([string]$name) {
    $lines = @()
    foreach ($root in Roots) {
        $lines += "== $($root.Current.ClassName) «$($root.Current.Name)» $($root.Current.BoundingRectangle)"
        foreach ($e in $root.FindAll($Descendants, [System.Windows.Automation.Condition]::TrueCondition)) {
            $c = $e.Current
            if ($c.IsKeyboardFocusable -or $c.AutomationId) {
                $lines += '{0,-14} id={1,-24} «{2}» {3}{4}' -f ($c.ControlType.ProgrammaticName -replace 'ControlType\.'), $c.AutomationId, $c.Name,
                    $c.BoundingRectangle, $(if ($c.IsEnabled) { '' } else { ' выкл.' })
            }
        }
    }
    [IO.File]::WriteAllLines("$out\$name.txt", [string[]]$lines)
}
# Элементы, до которых можно дойти клавиатурой, обязаны иметь имя.
function Unnamed {
    foreach ($root in Roots) {
        foreach ($e in $root.FindAll($Descendants, [System.Windows.Automation.Condition]::TrueCondition)) {
            $c = $e.Current
            if ($c.IsKeyboardFocusable -and -not $c.IsOffscreen -and -not $c.Name) {
                '{0} id={1}' -f ($c.ControlType.ProgrammaticName -replace 'ControlType\.'), $c.AutomationId
            }
        }
    }
}
# $name отделяет данные сценария от остальных. -Keep: запустить снова с теми же данными и настройками.
function Start-App([string]$theme, [bool]$visibleInShots, [string]$arguments = '', [hashtable]$more = @{}, [string]$name = '', [switch]$Keep) {
    $script:Data = Join-Path $env:TEMP "sk-ui-$theme-$visibleInShots-$($more.Count)$name"
    $script:Files = Join-Path $script:Data 'files'
    New-Item -ItemType Directory -Force $script:Files | Out-Null
    $env:SK_DATA_DIR = $script:Data
    $env:SK_TRACE_ERRORS = '1'
    $env:SK_UI_SCREENSHOTS = $(if ($visibleInShots) { '1' } else { $null })
    if (-not $Keep) {
        $settings = @{ general = @{ theme = $theme; firstRunDone = $true; autostartAsked = $true }; folders = @{ mode = 'shared'; shared = $script:Files }; video = @{ countdown = 0 } }
        foreach ($key in $more.Keys) { $settings[$key] = $more[$key] }
        [IO.File]::WriteAllText("$($script:Data)\settings.json", ($settings | ConvertTo-Json -Depth 5))
    }
    $start = @{ FilePath = 'build\bin\Release\Shtrihkadr\Shtrihkadr.exe'; PassThru = $true }
    if ($arguments) { $start.ArgumentList = $arguments }
    $script:App = Start-Process @start
    [void]$script:App.Handle
}
function Stop-App {
    if ($script:App.HasExited) { return }
    & build\bin\Release\Shtrihkadr\Shtrihkadr.exe --quit
    if (-not $script:App.WaitForExit(10000)) { $script:App.Kill() }
}
