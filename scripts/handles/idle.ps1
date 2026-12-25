# Простой: программа стоит без команд, с панелью на экране или только в трее, а число дескрипторов смотрится со стороны. Подключается точкой из
# check-handles.ps1. Окна программы видны только именем класса, заголовков в отчёте нет.
Add-Type -TypeDefinition @'
using System; using System.Collections.Generic; using System.Runtime.InteropServices;
public static class IdleWatch {
    delegate bool EnumProc(IntPtr window, IntPtr data);
    [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc callback, IntPtr data);
    [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr parent, EnumProc callback, IntPtr data);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern IntPtr FindWindowEx(IntPtr parent, IntPtr after, string name, string title);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr window);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr window, out uint process);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetClassName(IntPtr window, System.Text.StringBuilder text, int size);
    [StructLayout(LayoutKind.Sequential)] struct LastInput { public uint size; public uint tick; }
    [DllImport("user32.dll")] static extern bool GetLastInputInfo(ref LastInput info);
    // Сколько секунд никто не трогал компьютер: по этому числу видно, гас ли экран и работал ли кто-то рядом.
    public static int UserIdle() {
        var info = new LastInput(); info.size = 8; if (!GetLastInputInfo(ref info)) return -1;
        return (int)(unchecked((uint)Environment.TickCount - info.tick) / 1000);
    }
    // Верхние, дочерние и служебные окна программы: имя класса и число.
    public static string Windows(int process) {
        var found = new SortedDictionary<string, int>(); var seen = new Dictionary<IntPtr, bool>();
        Action<IntPtr, string> add = (window, kind) => {
            uint owner; GetWindowThreadProcessId(window, out owner); if (owner != process || seen.ContainsKey(window)) return;
            seen[window] = true; var text = new System.Text.StringBuilder(80); GetClassName(window, text, 80);
            string name = text + " " + kind + (IsWindowVisible(window) ? " видимое" : " скрытое"); int count; found.TryGetValue(name, out count); found[name] = count + 1;
        };
        EnumWindows((w, d) => { add(w, "верхнее"); EnumChildWindows(w, (c, e) => { add(c, "дочернее"); return true; }, IntPtr.Zero); return true; }, IntPtr.Zero);
        IntPtr messages = new IntPtr(-3);
        for (IntPtr h = FindWindowEx(messages, IntPtr.Zero, null, null); h != IntPtr.Zero; h = FindWindowEx(messages, h, null, null)) add(h, "служебное");
        var parts = new List<string>(); foreach (var pair in found) parts.Add(pair.Key + " x" + pair.Value);
        return string.Join("; ", parts.ToArray());
    }
}
'@

# Медианы трёх равных частей ряда. Разовая ступень меняет одну разность из двух, непрерывный рост — обе.
function Get-Thirds([int[]]$values) {
    $third = [int][Math]::Floor($values.Count / 3)
    foreach ($k in 3, 2, 1) {
        $first = $values.Count - $k * $third
        @($values[$first..($first + $third - 1)] | Sort-Object)[[int][Math]::Floor($third / 2)]
    }
}

# Первая минута уходит на карточки и освобождение памяти, дальше замер каждые 30 секунд. Разовая ступень
# допустима и описывается отдельно: время, типы, окна, модули.
function Run-Idle([string]$name, $plan, [int]$minutes) {
    $timer = [Diagnostics.Stopwatch]::StartNew(); $handles = @(); $users = @()
    if ($plan.records) { Select-Own; for ($i = 1; $i -le $plan.records; $i++) { Run-Cycle $plan $i } }
    if ($plan.tray) {
        [void](Use-Element (ById 'CardClose-saved' 2))
        # Сочетание панели теперь только сворачивает её: в трей убирает пункт меню.
        [void](Use-Element (ById 'More')); if (-not (Use-Element (ById 'MoreHide' 5))) { throw 'Нет пункта «Убрать в трей»' }
        if (-not (WaitFor { -not (ById 'Grip' 0) -and -not (ById 'Expand' 0) } 10)) { throw 'Панель не скрылась' }
    }
    [void](Add-Sample $name 'до простоя' $timer); $events = @(Journal-Lines).Count
    Start-Sleep -Seconds 60
    $typesBefore = [HandleTypes]::Count($script:App.Handle); $windowsBefore = [IdleWatch]::Windows($script:App.Id); $last = $null
    $modules = @($script:App.Modules | ForEach-Object ModuleName)
    $typeLines.Add("== $name"); $typeLines.Add("окна в начале: $windowsBefore")
    $watch = [Diagnostics.Stopwatch]::StartNew(); $step = 0
    while ($watch.Elapsed.TotalMinutes -lt $minutes) {
        if ($script:App.HasExited) { throw "Программа завершилась с кодом $($script:App.ExitCode)" }
        $sample = Add-Sample $name "простой+$([int]$watch.Elapsed.TotalSeconds)" $timer; $handles += $sample.Handles
        $types = [HandleTypes]::Count($script:App.Handle); $user = [HandleTypes]::GetGuiResources($script:App.Handle, 1); $users += $user
        # Ступень описывается сразу: потом по одному итогу не понять, что и когда прибавилось.
        if ($last -and ([Math]::Abs($sample.Handles - $last.Handles) -ge 10 -or [Math]::Abs($user - $last.User) -ge 3)) {
            $typeLines.Add("$((Get-Date).ToString('HH:mm:ss')), $([int]$watch.Elapsed.TotalSeconds) с, без ввода $([IdleWatch]::UserIdle()) с: $($last.Handles) -> $($sample.Handles), USER $($last.User) -> ${user}: $([HandleTypes]::Growth($last.Types, $types))")
            $script:App.Refresh(); $loaded = @($script:App.Modules | ForEach-Object ModuleName); $fresh = @($loaded | Where-Object { $_ -notin $modules }); $modules = $loaded
            $typeLines.Add("  окна: $([IdleWatch]::Windows($script:App.Id)); мониторов $([System.Windows.Forms.Screen]::AllScreens.Count); новые модули: $(if ($fresh) { $fresh -join ' ' } else { 'нет' })")
        }
        $last = @{ Handles = $sample.Handles; User = $user; Types = $types }; $step++
        $rest = $step * 30 - $watch.Elapsed.TotalSeconds; if ($rest -gt 0) { Start-Sleep -Milliseconds ([int]($rest * 1000)) }
    }
    $typeLines.Add("за весь простой: $([HandleTypes]::Growth($typesBefore, $last.Types))"); $typeLines.Add("окна в конце: $([IdleWatch]::Windows($script:App.Id))")
    $h = @(Get-Thirds $handles); $u = @(Get-Thirds $users); $fresh = @(Journal-Lines).Count - $events
    $growing = ($h[1] - $h[0] -gt 10 -and $h[2] - $h[1] -gt 10) -or ($u[1] - $u[0] -gt 2 -and $u[2] - $u[1] -gt 2)
    Check "${name}: в простое дескрипторы и USER не прибывают без остановки" (-not $growing) "дескрипторы $($h -join ' → '), USER $($u -join ' → '); наибольшее $(($handles | Measure-Object -Maximum).Maximum); новых строк журнала $fresh; ряд: $($handles -join ' ')"
    $script:Report += "${name}: за простой $minutes мин прибавилось $($handles[-1] - $handles[0]), разбивка по типам в types.txt"
}

# Сообщения об экране, теме, блокировке и сне уходят только служебному окну своей программы: сам компьютер не
# блокируется, не засыпает и параметров не меняет. Недели в трее — это сотни таких сообщений.
function Run-Messages([string]$name, $plan) {
    Select-Own; Run-Cycle $plan 1; Start-Sleep -Seconds 10
    $timer = [Diagnostics.Stopwatch]::StartNew(); $handles = @(); [void](Add-Sample $name '0' $timer)
    $round = @(0x7E, 32), @(0x1A, 0), @(0x1A, 0x2F), @(0x31A, 0), @(0x2B1, 7), @(0x2B1, 8), @(0x218, 4), @(0x218, 0x12)
    for ($i = 1; $i -le 50; $i++) {
        foreach ($m in $round) {
            if ([Native]::Send($script:Host_, $m[0], [IntPtr]$m[1], [IntPtr]::Zero) -eq -1) { throw "Нет ответа на сообщение $($m[0]), раз $i" }
        }
        Start-Sleep -Seconds 1
        if ($script:App.HasExited) { throw "Программа завершилась с кодом $($script:App.ExitCode)" }
        $handles += (Add-Sample $name "$i" $timer).Handles
    }
    Run-Cycle $plan 2  # после всех сообщений программа по-прежнему записывает
    $g = Measure-HandleGrowth $handles
    Check "${name}: 50 раз экран, тема, блокировка и сон без накопления дескрипторов" $g.Steady "уровни $($g.Levels -join ' → '); прирост за 10 $($g.Pace), между крайними $($g.Edges)"
}
