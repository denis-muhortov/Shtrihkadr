# Общие шаги сценариев capture.ps1: захват экрана, выделение области, разбор роликов и снимков. Сам ничего не проверяет.
Add-Type -ReferencedAssemblies System.Drawing @'
using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;
public static class CaptureCheckNative {
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
    [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X, Y; }
    [StructLayout(LayoutKind.Sequential)] struct CURSORINFO { public int Size, Flags; public IntPtr Cursor; public POINT At; }
    [DllImport("dwmapi.dll")] static extern int DwmGetWindowAttribute(IntPtr w, int attribute, out RECT r, int size);
    [DllImport("user32.dll")] static extern bool ClientToScreen(IntPtr w, ref POINT p);
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr w, out RECT r);
    [DllImport("user32.dll")] static extern bool SetWindowPos(IntPtr w, IntPtr after, int x, int y, int cx, int cy, uint flags);
    [DllImport("user32.dll")] static extern bool SetForegroundWindow(IntPtr w);
    [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] static extern IntPtr WindowFromPoint(POINT p);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr w, out uint process);
    [DllImport("user32.dll")] static extern void keybd_event(byte key, byte scan, uint flags, UIntPtr extra);
    [DllImport("user32.dll")] static extern bool GetCursorInfo(ref CURSORINFO info);
    [DllImport("user32.dll")] public static extern uint GetDpiForWindow(IntPtr w);
    static int[] Box(RECT r) { return new int[] { r.L, r.T, r.R - r.L, r.B - r.T }; }
    // Видимая рамка окна: её и отдаёт захват окна.
    public static int[] Frame(IntPtr w) { RECT r; DwmGetWindowAttribute(w, 9, out r, 16); return Box(r); }
    public static int[] Outer(IntPtr w) { RECT r; GetWindowRect(w, out r); return Box(r); }
    public static int[] Client(IntPtr w) { POINT p = new POINT(); ClientToScreen(w, ref p); return new int[] { p.X, p.Y }; }
    public static void Raise(IntPtr w) {
        SetWindowPos(w, (IntPtr)(-1), 0, 0, 0, 0, 0x13); SetWindowPos(w, (IntPtr)(-2), 0, 0, 0, 0, 0x13); SetForegroundWindow(w);
    }
    public static int OwnerAt(int x, int y) {
        POINT p; p.X = x; p.Y = y; uint owner; GetWindowThreadProcessId(WindowFromPoint(p), out owner); return (int)owner;
    }
    public static int ActiveOwner() { uint owner; GetWindowThreadProcessId(GetForegroundWindow(), out owner); return (int)owner; }
    public static void CtrlChord(byte key) {
        byte[] keys = { 0x11, key, key, 0x11 };
        for (int i = 0; i < 4; i++) { keybd_event(keys[i], 0, i < 2 ? 0u : 2u, UIntPtr.Zero); System.Threading.Thread.Sleep(60); }
    }
    // 1 — курсор показан, 0 — скрыт программой, 2 — подавлен Windows, -1 — нет ответа.
    public static int CursorFlags() {
        CURSORINFO i = new CURSORINFO(); i.Size = Marshal.SizeOf(typeof(CURSORINFO)); return GetCursorInfo(ref i) ? i.Flags : -1;
    }
    static byte[] Bytes(Bitmap m) {
        BitmapData d = m.LockBits(new Rectangle(0, 0, m.Width, m.Height), ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb);
        byte[] bytes = new byte[d.Stride * d.Height]; Marshal.Copy(d.Scan0, bytes, 0, bytes.Length); m.UnlockBits(d); return bytes;
    }
    static bool Differs(byte[] x, int i, int b, int g, int r, int tolerance) {
        return Math.Abs(x[i] - b) > tolerance || Math.Abs(x[i + 1] - g) > tolerance || Math.Abs(x[i + 2] - r) > tolerance;
    }
    // Сколько пикселей различается; -1, если размеры разные.
    public static int Diff(Bitmap a, Bitmap b, int tolerance) {
        if (a.Width != b.Width || a.Height != b.Height) return -1;
        byte[] x = Bytes(a), y = Bytes(b); int count = 0;
        for (int i = 0; i < x.Length; i += 4) if (Differs(x, i, y[i], y[i + 1], y[i + 2], tolerance)) count++;
        return count;
    }
    // Сколько пикселей участка не того цвета; -1, если участок выходит за картинку.
    public static int Other(Bitmap m, int left, int top, int w, int h, int rgb, int tolerance) {
        if (left < 0 || top < 0 || left + w > m.Width || top + h > m.Height) return -1;
        byte[] x = Bytes(m); int count = 0;
        for (int row = top; row < top + h; row++)
            for (int column = left; column < left + w; column++)
                if (Differs(x, (row * m.Width + column) * 4, rgb & 255, (rgb >> 8) & 255, (rgb >> 16) & 255, tolerance)) count++;
        return count;
    }
}
'@
$script:CapHelpers = @()

# ---- Обвязка сценария ----
function Cap-Run([string]$capId, [scriptblock]$capBody) {
    Get-Process Shtrihkadr -ErrorAction SilentlyContinue | Stop-Process -Force; $capDone = $false; try { & $capBody; $capDone = $true }
    finally {
        if (-not $capDone) { Shot "$capId-сбой"; Tree "$capId-сбой" }; Stop-Tone
        foreach ($helper in $script:CapHelpers) { if (-not $helper.HasExited) { $helper.Kill() } }; $script:CapHelpers = @()
        if ($script:App) { Stop-App }
    }
}
function Cap-App([string]$id, [bool]$inShots, [hashtable]$more = @{}) {
    Remove-Item "$env:TEMP\sk-ui-light-$inShots-$($more.Count)-cap-$id" -Recurse -Force -ErrorAction SilentlyContinue
    Start-App 'light' $inShots '' $more "-cap-$id"; if (-not (ById 'Record' 20)) { throw 'Панель не появилась' }
}
# X, Y — угол клиентской части на экране; OX, OY — он же внутри кадра захвата окна; FW, FH — размер этого кадра.
function Cap-Scene {
    $handle = [IntPtr]$sceneWindow.Current.NativeWindowHandle; [CaptureCheckNative]::Raise($handle); Start-Sleep -Milliseconds 300
    $frame = [CaptureCheckNative]::Frame($handle); $client = [CaptureCheckNative]::Client($handle)
    [pscustomobject]@{ Handle = $handle; X = $client[0]; Y = $client[1]; FW = $frame[2]; FH = $frame[3]
        OX = $client[0] - $frame[0]; OY = $client[1] - $frame[1] }
}
function Cap-Grab([int]$x, [int]$y, [int]$w, [int]$h) {
    $bitmap = New-Object System.Drawing.Bitmap $w, $h; $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    $graphics.CopyFromScreen($x, $y, 0, 0, (New-Object System.Drawing.Size $w, $h)); $graphics.Dispose(); $bitmap
}
# Окно одного цвета (или с полем ввода) в отдельном процессе.
function Cap-Form([int]$rgb, [int]$x, [int]$y, [int]$w, [int]$h, [bool]$onTop, [switch]$Field) {
    $code = ("Add-Type -AssemblyName System.Windows.Forms, System.Drawing; `$f = New-Object System.Windows.Forms.Form; " +
        "`$f.FormBorderStyle = 'None'; `$f.StartPosition = 'Manual'; `$f.ShowInTaskbar = `$false; `$f.TopMost = `${5}; " +
        "`$f.Location = New-Object System.Drawing.Point {0}, {1}; `$f.Size = New-Object System.Drawing.Size {2}, {3}; " +
        "`$f.BackColor = [System.Drawing.ColorTranslator]::FromHtml('#{4:X6}'); ") -f $x, $y, $w, $h, $rgb, $onTop
    if ($Field) { $code += "`$t = New-Object System.Windows.Forms.TextBox; `$t.Multiline = `$true; `$t.Dock = 'Fill'; `$f.Controls.Add(`$t); " }
    $code += '[void]$f.ShowDialog()'; $encoded = [Convert]::ToBase64String([Text.Encoding]::Unicode.GetBytes($code))
    $form = Start-Process powershell -PassThru -ArgumentList '-NoProfile', '-WindowStyle', 'Hidden', '-EncodedCommand', $encoded
    $script:CapHelpers += $form; $shown = WaitFor { [CaptureCheckNative]::OwnerAt($x + 8, $y + $h - 8) -eq $form.Id } 30
    if (-not $shown) { throw 'Вспомогательное окно не появилось' }; Start-Sleep -Milliseconds 500; $form
}

# ---- Выделение области: мышь, затем точный размер цифрами «ширина x высота» ----
function Cap-Overlay { Roots | Where-Object { $_.Current.Name -like 'Выделение области*' } | Select-Object -First 1 }
function Cap-Select([int]$x, [int]$y, [int]$w, [int]$h) {
    $overlay = WaitFor { Cap-Overlay } 8; if (-not $overlay) { Check 'Выделение области открылось' $false; throw 'Нет окна выделения' }
    Start-Sleep -Milliseconds 300; Drag $x $y ($x + $w - 20) ($y + $h - 20); Keys ('{0}x{1}{{ENTER}}' -f $w, $h); $title = $overlay.Current.Name
    Check "Выделено ровно $w × $h" ($title -like "*$w × $h*") $title; Keys '{ENTER}'
    Check 'Выделение закрылось по Enter' ([bool](WaitFor { -not (Cap-Overlay) } 5)); [void][Native]::SetCursorPos(1880, 1000)
}
function Cap-Region([int]$x, [int]$y, [int]$w, [int]$h) {
    Press-Id 'Source'; Press-Id 'SourceTabRegion'; Press-Id 'SourcePickRegion'; Cap-Select $x $y $w $h; Start-Sleep -Milliseconds 500
}

# ---- Ролики и снимки ----
function Cap-Record {
    Press-Id 'Record'; if (-not (ById 'Stop' 15)) { throw 'Запись не началась' }
}
# Только корень папки: временная сборка лежит глубже, и общий Stop-Recording может принять её за готовый ролик.
function Cap-Stop([string]$label) {
    $capKnown = @(Get-ChildItem $script:Files -Filter *.mp4 -File | ForEach-Object FullName); Press-Id 'Stop'
    $file = WaitFor {
        Get-ChildItem $script:Files -Filter *.mp4 -File | Where-Object { $_.FullName -notin $capKnown -and $_.Length -gt 0 } | Select-Object -First 1
    } 40
    [void](ById 'Record' 30)
    Check "${label}: ролик сохранён" ([bool]$file); if (-not $file) { throw "${label}: нет ролика" }; $file.FullName
}
function Cap-A([int]$x, [int]$y, [int]$w, [int]$h, [string]$rgb, [int]$tolerance = 18) { "$x,$y,$w,$h,$rgb,$tolerance" }
function Cap-Probe([string]$file, [string[]]$areas, [string[]]$more = @()) {
    $list = @(); foreach ($area in $areas) { $list += '--area', $area }; Probe $file ($list + $more)
}
# Участок нужного цвета на каждом кадре. Пустой ролик проверку не проходит.
function Cap-Always([string]$label, $probe, [int]$index) {
    $area = $probe.areas[$index]
    Check $label ($probe.frames -gt 30 -and $area.miss -eq 0) "кадров $($probe.frames), мимо $($area.miss), с $($area.firstMiss) с, цвет там $($area.missColor)"
}
function Cap-Load([string]$path) {
    $source = New-Object System.Drawing.Bitmap $path; $copy = New-Object System.Drawing.Bitmap $source; $source.Dispose(); $copy
}
# Выполнить действие и дождаться нового PNG. Возвращает картинку или пусто.
function Cap-NewPicture([scriptblock]$capAction) {
    $capKnown = @(Pictures | ForEach-Object FullName); [void](& $capAction)
    WaitFor {
        $capFile = Pictures | Where-Object { $_.FullName -notin $capKnown } | Select-Object -First 1
        if ($capFile) { try { Cap-Load $capFile.FullName } catch { } }
    } 12
}
function Cap-Mode([string]$id) { Press-Id 'CameraModes'; Press-Id $id }
