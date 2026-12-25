# Общие шаги сценариев settings.ps1, keyboard.ps1 и folders.ps1: запуск, файлы, щелчки, пиксели экрана.
Add-Type -ReferencedAssemblies System.Drawing @'
using System; using System.Drawing; using System.Drawing.Imaging; using System.Runtime.InteropServices;
public static class SkAcceptSettings {
    [DllImport("user32.dll")] public static extern int GetWindowLong(IntPtr window, int index);
    [DllImport("user32.dll")] public static extern uint GetDpiForWindow(IntPtr window);
    [DllImport("user32.dll")] public static extern bool RegisterHotKey(IntPtr window, int id, uint mods, uint key);
    [DllImport("user32.dll")] public static extern bool UnregisterHotKey(IntPtr window, int id);
    [DllImport("user32.dll")] static extern int GetSysColor(int index);
    [DllImport("user32.dll")] static extern void keybd_event(byte key, byte scan, uint flags, UIntPtr extra);
    // Клавишу держат: нажатий несколько, отпускание одно. SendKeys так не умеет.
    public static void Hold(byte with, byte key, int times, int pause) {
        if (with != 0) keybd_event(with, 0, 0, UIntPtr.Zero);
        try { for (int i = 0; i < times; i++) { keybd_event(key, 0, 0, UIntPtr.Zero); System.Threading.Thread.Sleep(pause); } }
        finally { keybd_event(key, 0, 2, UIntPtr.Zero); if (with != 0) keybd_event(with, 0, 2, UIntPtr.Zero); }
    }
    // Фон окна в действующей теме Windows, RRGGBB.
    public static int WindowColor() { int c = GetSysColor(5); return (c & 255) << 16 | (c & 0xFF00) | (c >> 16) & 255; }
    [StructLayout(LayoutKind.Sequential)] struct Contrast { public uint size; public uint flags; public IntPtr scheme; }
    [DllImport("user32.dll", EntryPoint = "SystemParametersInfoW")] static extern bool Spi(uint action, uint size, ref Contrast data, uint ini);
    static Contrast Blank() { var c = new Contrast(); c.size = (uint)Marshal.SizeOf(typeof(Contrast)); return c; }
    public static uint ContrastFlags() { var c = Blank(); Spi(0x42, c.size, ref c, 0); return c.flags; }
    public static bool SetContrast(uint flags) {
        var c = Blank(); c.flags = flags; c.scheme = Marshal.StringToHGlobalUni("High Contrast Black"); return Spi(0x43, c.size, ref c, 3);
    }
    [DllImport("shell32.dll", CharSet = CharSet.Unicode)]
    static extern int SHSetKnownFolderPath([MarshalAs(UnmanagedType.LPStruct)] Guid id, uint flags, IntPtr token, string path);
    public static int MoveVideos(string path) { return SHSetKnownFolderPath(new Guid("18989B1D-99B5-455B-841C-AB7C74E4DDFC"), 0, IntPtr.Zero, path); }
    static int[] Bits(Bitmap b) {
        var d = b.LockBits(new Rectangle(0, 0, b.Width, b.Height), ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb);
        var a = new int[b.Width * b.Height]; Marshal.Copy(d.Scan0, a, 0, a.Length); b.UnlockBits(d); return a;
    }
    public static int[] Screen(int x, int y, int w, int h) {
        using (var b = new Bitmap(w, h, PixelFormat.Format32bppArgb)) {
            using (var g = Graphics.FromImage(b)) g.CopyFromScreen(x, y, 0, 0, new Size(w, h));
            return Bits(b);
        }
    }
    // Участок картинки, обрезанный по её границам.
    public static int[] Part(Bitmap source, int x, int y, int w, int h) {
        var r = Rectangle.Intersect(new Rectangle(x, y, w, h), new Rectangle(0, 0, source.Width, source.Height));
        using (var b = source.Clone(r, PixelFormat.Format32bppArgb)) return Bits(b);
    }
    static bool Near(int p, int q, int tol) {
        for (int s = 0; s <= 16; s += 8) if (Math.Abs(((p >> s) & 255) - ((q >> s) & 255)) > tol) return false;
        return true;
    }
    public static int Differ(int[] a, int[] b, int tol) {
        if (a.Length != b.Length) return int.MaxValue;
        int n = 0; for (int i = 0; i < a.Length; i++) if (!Near(a[i], b[i], tol)) n++; return n;
    }
    public static int Like(int[] a, int rgb, int tol) { int n = 0; foreach (var p in a) if (Near(p, rgb, tol)) n++; return n; }
    // Надпись сокращена многоточием: у правого края последней строки видны только точки у нижней линии букв.
    // Имя элемента здесь не поможет: в нём всегда полный текст.
    public static bool Dotted(int[] p, int w, int h) {
        var count = new System.Collections.Generic.Dictionary<int, int>(); int back = 0, most = 0;
        foreach (var c in p) { int n; count.TryGetValue(c, out n); count[c] = ++n; if (n > most) { most = n; back = c; } }
        Func<int, int, bool> ink = (x, y) => !Near(p[y * w + x], back, 60);
        int bottom = -1, top = -1, gap = 0;
        for (int y = h - 1; y >= 0 && gap <= 2; y--) {
            bool any = false; for (int x = 0; x < w && !any; x++) any = ink(x, y);
            if (any) { if (bottom < 0) bottom = y; top = y; gap = 0; } else if (bottom >= 0) gap++;
        }
        int size = bottom - top + 1, right = -1; if (bottom < 0 || size < 6) return false;
        for (int x = w - 1; x >= 0 && right < 0; x--) for (int y = top; y <= bottom; y++) if (ink(x, y)) { right = x; break; }
        int low = -1, high = h;
        for (int x = Math.Max(0, right - Math.Max(4, size * 45 / 100)); x <= right; x++)
            for (int y = top; y <= bottom; y++) if (ink(x, y)) { low = Math.Max(low, y); high = Math.Min(high, y); }
        return low - high + 1 <= size * 35 / 100 && high >= top + size / 2;
    }
    public static int Dark(int[] a) { int n = 0; foreach (var p in a) if (((p >> 16) & 255) + ((p >> 8) & 255) + (p & 255) < 300) n++; return n; }
}
'@

$stExe = Join-Path (Get-Location).Path 'build\bin\Release\Shtrihkadr\Shtrihkadr.exe'

# Снятый здесь процесс не должен считаться аварийным завершением; упавший сам остаётся на виду у Section.
function St-Quit {
    $alive = $script:App -and -not $script:App.HasExited
    Get-Process Shtrihkadr -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
    if ($alive) { $script:App = $null }
}
# Уборка в finally: снимок сбоя делается раньше, чем программа будет снята.
function St-Clean([bool]$stDone, [string]$stTag) {
    if (-not $stDone) { try { Shot "$stTag-сбой"; Tree "$stTag-сбой" } catch { Write-Host "Снимок сбоя: $($_.Exception.Message)" } }
    St-Quit
}

# Чистые данные и ни одной прежней копии программы: иначе второй запуск только покажет старую.
function St-Start([string]$name, [hashtable]$more = @{}, [string]$arguments = '') {
    St-Quit; [void](WaitFor { -not (Get-Process Shtrihkadr -ErrorAction SilentlyContinue) } 5)
    Remove-Item "$env:TEMP\sk-ui-light-True-*-st-$name" -Recurse -Force -ErrorAction SilentlyContinue; Start-App 'light' $true $arguments $more "-st-$name"
    if (-not (ById 'Record' 15)) { throw 'Панель не появилась' }
}
# Повторный запуск с теми же данными.
function St-Again {
    $script:App = Start-Process $stExe -PassThru; [void]$script:App.Handle; if (-not (ById 'Record' 15)) { throw 'Панель не появилась после перезапуска' }
}
function St-Json { Get-Content "$($script:Data)\settings.json" -Raw -Encoding UTF8 | ConvertFrom-Json }
function St-Folders([hashtable]$values) {
    $json = St-Json; foreach ($key in $values.Keys) { $json.folders | Add-Member -Force NoteProperty $key $values[$key] }
    [IO.File]::WriteAllText("$($script:Data)\settings.json", ($json | ConvertTo-Json -Depth 8))
}
function St-Condition($property, $value) { New-Object System.Windows.Automation.PropertyCondition $property, $value }
function St-Root([string]$id) { $c = St-Condition $UIA::AutomationIdProperty $id; Roots | Where-Object { $_.FindFirst($Descendants, $c) } }
function St-Settings([string]$nav) { Press-Id 'More'; Press-Id 'MoreSettings'; [void](ById $nav 10); Press-Id $nav }
function St-Close([string]$title) {
    $window = Roots | Where-Object { $_.Current.Name -like $title } | Select-Object -First 1
    if ($window) { $window.GetCurrentPattern([System.Windows.Automation.WindowPattern]::Pattern).Close() }; Start-Sleep -Milliseconds 400
}
function St-Mouse([double]$x, [double]$y) {
    [void][Native]::SetCursorPos($x, $y); Start-Sleep -Milliseconds 100
    [Native]::Press(); Start-Sleep -Milliseconds 50; [Native]::Release(); Start-Sleep -Milliseconds 300
}
function St-Files([string]$dir, [string]$filter) { @(Get-ChildItem $dir -Filter $filter -ErrorAction SilentlyContinue) }
function St-Known([string]$dir, [string]$filter) { @(St-Files $dir $filter | ForEach-Object FullName) }
function St-New([string]$dir, [string]$filter, $known, [double]$seconds = 10) {
    WaitFor { St-Files $dir $filter | Where-Object { $_.FullName -notin $known -and $_.Length -gt 0 } | Select-Object -First 1 } $seconds
}
# Ждёт ролик только в корне папки: временная сборка лежит глубже и результатом не считается.
function St-Stop([string]$dir) { $known = St-Known $dir '*.mp4'; Press-Id 'Stop'; St-New $dir '*.mp4' $known 30; [void](ById 'Record' 30) }
function St-Record([string]$dir) {
    Press-Id 'Record'; if (-not (ById 'Stop' 10)) { return }; Start-Sleep -Milliseconds 1500; St-Stop $dir
}
function St-Monitor-Shot { Press-Id 'CameraModes'; Press-Id 'ShotMonitor' }
function St-Take([string]$dir) { $known = St-Known $dir '*.png'; St-Monitor-Shot; St-New $dir '*.png' $known }
# Элементы, которых нет, которые вышли за экран или срезаны краем своего окна: внутри окна до края всегда есть поле.
function St-Offscreen([string[]]$ids) {
    $w = [System.Windows.Forms.Screen]::PrimaryScreen.WorkingArea
    @(foreach ($id in $ids) {
        $e = ById $id 3; if ($e) { $r = $e.Current.BoundingRectangle }
        if (-not $e -or $r.Width -le 0 -or $r.Left -lt $w.Left -or $r.Top -lt $w.Top -or $r.Right -gt $w.Right -or $r.Bottom -gt $w.Bottom) { $id; continue }
        $own = St-Root $id | Select-Object -First 1; if (-not $own) { continue }; $o = $own.Current.BoundingRectangle
        if ($r.Left -lt $o.Left + 2 -or $r.Top -lt $o.Top + 2 -or $r.Right -gt $o.Right - 2 -or $r.Bottom -gt $o.Bottom - 2) { "$id срезан окном" }
    }) -join ', '
}

function St-Focused { [System.Windows.Automation.AutomationElement]::FocusedElement.Current.AutomationId }
function St-Focus([string]$id) { for ($i = 0; $i -lt 12 -and (St-Focused) -ne $id; $i++) { Keys '{TAB}' } }
function St-Now { [System.Windows.Automation.AutomationElement]::FocusedElement.Current }
function St-Reach([string]$like) {
    $trail = @()
    for ($i = 0; $i -lt 40; $i++) { $id = (St-Now).AutomationId; if ($id -like $like) { return $true }; $trail += $id; Keys '{TAB}' }
    Write-Host "Не дошли до ${like}: $($trail -join ' > ')"; $false
}
# Рамка меряется у фокуса, пришедшего с клавиатуры: программный может быть без неё. Фокус остаётся на том же элементе.
function St-Ring([switch]$Fresh) {
    if ($Fresh) { Keys '{TAB}'; Keys '+{TAB}' }
    $b = (St-Now).BoundingRectangle; $area = @(($b.X - 5), ($b.Y - 5), ($b.Width + 10), ($b.Height + 10))
    $lit = [SkAcceptSettings]::Screen($area[0], $area[1], $area[2], $area[3]); Keys '{TAB}'
    $n = [SkAcceptSettings]::Differ($lit, [SkAcceptSettings]::Screen($area[0], $area[1], $area[2], $area[3]), 40); Keys '+{TAB}'; $n
}
function St-Dotted($element) {
    $b = $element.Current.BoundingRectangle; $w, $h = [int]$b.Width, [int]$b.Height
    $w -ge 8 -and $h -ge 6 -and [SkAcceptSettings]::Dotted([SkAcceptSettings]::Screen([int]$b.X, [int]$b.Y, $w, $h), $w, $h)
}
# Видимые надписи, сокращённые многоточием. $allow — названия окон и файлов: у них длина любая.
# У надписи со своим многоточием («Скрыть участок…») оно, наоборот, обязано быть видно: иначе конец срезан.
function St-Cut([string[]]$allow = @()) {
    $texts = St-Condition $UIA::ControlTypeProperty ([System.Windows.Automation.ControlType]::Text)
    @(foreach ($root in Roots) { foreach ($e in $root.FindAll($Descendants, $texts)) {
        $name = $e.Current.Name; if ($e.Current.IsOffscreen -or -not $name -or ($allow | Where-Object { $name -like $_ })) { continue }
        if ((St-Dotted $e) -ne ($name -match '(…|\.\.\.)$')) { "$($e.Current.AutomationId) «$name»" }
    } }) -join '; '
}
function St-Click($element) { $r = $element.Current.BoundingRectangle; St-Mouse ($r.X + $r.Width / 2) ($r.Y + $r.Height / 2) }
function St-Names([string]$place) {
    $kinds = New-Object System.Windows.Automation.OrCondition (St-Condition $UIA::ControlTypeProperty ([System.Windows.Automation.ControlType]::Button)),
        (St-Condition $UIA::ControlTypeProperty ([System.Windows.Automation.ControlType]::MenuItem))
    $all = @(foreach ($root in Roots) { foreach ($e in $root.FindAll($Descendants, $kinds)) { if (-not $e.Current.IsOffscreen) { $e } } })
    $bad = @($all | Where-Object { -not $_.Current.Name } | ForEach-Object { "id=$($_.Current.AutomationId)" })
    Check "A16: у всех кнопок и пунктов меню есть имена: $place" ($all.Count -gt 0 -and $bad.Count -eq 0) "всего $($all.Count); без имени: $($bad -join '; ')"
}
