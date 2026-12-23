# Приёмка: захват, снимки, маски, эффекты (A03, A04, A07, A09, A10, A11). Подключается из ui-acceptance.ps1.
# Ролики разбирает media_probe, снимки сравниваются по пикселям. Участки «клиентские» считаются от угла сцены.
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

Section 'A03 · Экран, окно и область' {
    Cap-Run 'A03' {
        Cap-App 'a03' $false   # без SK_UI_SCREENSHOTS: окна программы исключены из захвата, как у пользователя
        $sc = Cap-Scene
        # Под панелью однотонная подложка: в ролике на этом месте должна быть она.
        $grip = (ById 'Grip').Current.BoundingRectangle; $dots = (ById 'More').Current.BoundingRectangle
        [void](Cap-Form 0xC06000 ([int]$grip.X - 150) 0 ([int]($dots.Right - $grip.X) + 300) 150 $false)
        $cover = Cap-Form 0xC020C0 ($sc.X + 230) ($sc.Y + 60) 330 200 $true; [void][Native]::SetCursorPos(1880, 900)

        Press-Id 'Source'; Press-Id 'SourceTabScreen'; [void](Use-Element (ById 'SourceMonitor1' 5)); Start-Sleep -Milliseconds 500; Keys '{ESC}'
        Cap-Record; Start-Sleep 1; $a = (ById 'Pause').Current.BoundingRectangle; $b = (ById 'Stop').Current.BoundingRectangle
        $px = [int][Math]::Min($a.X, $b.X); $py = [int][Math]::Max($a.Y, $b.Y)
        $pw = [int][Math]::Max($a.Right, $b.Right) - $px; $ph = [int][Math]::Min($a.Bottom, $b.Bottom) - $py
        Check 'Во время записи панель стоит на экране' ([CaptureCheckNative]::OwnerAt($px + $pw / 2, $py + $ph / 2) -eq $script:App.Id) "$px,$py $pw × $ph"
        Start-Sleep -Milliseconds 2500; $file = Cap-Stop 'Экран'
        $r = Cap-Probe $file @((Cap-A ($sc.X + 240) ($sc.Y + 70) 300 180 'C020C0' 24), (Cap-A ($sc.X + 1000) ($sc.Y + 50) 140 220 'F4A460'),
            (Cap-A $px $py $pw $ph 'C06000' 24)) @('--frame', "1.5,$($out.FullName)\A03-кадр-экран.png")
        Check 'Экран: кадр 1920 × 1080' ($r.width -eq 1920 -and $r.height -eq 1080) "$($r.width) × $($r.height)"
        Cap-Always 'Экран: перекрывающее окно видно' $r 0; Cap-Always 'Экран: открытая часть сцены на месте' $r 1
        Cap-Always 'Экран: вместо панели виден фон под ней' $r 2

        Pick-Scene; Check 'Постороннее окно всё ещё поверх сцены' ([CaptureCheckNative]::OwnerAt($sc.X + 390, $sc.Y + 160) -eq $cover.Id)
        Cap-Record; Start-Sleep -Milliseconds 3500; $file = Cap-Stop 'Окно'
        $r = Cap-Probe $file @((Cap-A ($sc.OX + 240) ($sc.OY + 70) 150 180 '8FBC8F'), (Cap-A ($sc.OX + 430) ($sc.OY + 70) 120 180 'F0E68C'),
            (Cap-A ($sc.OX + 250) ($sc.OY + 70) 290 180 'C020C0' 40)) @('--frame', "1.5,$($out.FullName)\A03-кадр-окно.png")
        Check 'Окно: кадр равен рамке окна' ($r.width -eq $sc.FW -and $r.height -eq $sc.FH) "$($r.width) × $($r.height), окно $($sc.FW) × $($sc.FH)"
        Cap-Always 'Окно: под посторонним окном видна клетка 2' $r 0; Cap-Always 'Окно: под посторонним окном видна клетка 3' $r 1
        Check 'Окно: постороннего цвета нет ни на одном кадре' ($r.frames -gt 30 -and $r.areas[2].match -eq 0) "совпало $($r.areas[2].match) из $($r.frames)"

        Cap-Region ($sc.X + 40) ($sc.Y + 40) 740 240; Cap-Record; Start-Sleep -Milliseconds 3500; Shot 'A03-запись-области'
        $file = Cap-Stop 'Область'
        $r = Cap-Probe $file @((Cap-A 200 30 300 180 'C020C0' 24), (Cap-A 10 10 150 220 '4682B4'), (Cap-A 580 10 150 220 'F08080')) @(
            '--frame', "1.5,$($out.FullName)\A03-кадр-область.png")
        Check 'Область: кадр 740 × 240' ($r.width -eq 740 -and $r.height -eq 240) "$($r.width) × $($r.height)"
        Cap-Always 'Область: перекрывающее окно видно' $r 0; Cap-Always 'Область: клетка 1 на месте' $r 1
        Cap-Always 'Область: клетка 4 на месте' $r 2
    }
}

Section 'A04 · Точная область, PNG, ролик и перо' {
    Cap-Run 'A04' {
        Cap-App 'a04' $false @{ pointer = @{ clicks = $true }; reducedMotion = 1 }   # кольцо клика без роста
        $sc = Cap-Scene; [void][Native]::SetCursorPos(1880, 1000)
        # Клетки 1 и 2 с белым промежутком: сдвиг на пиксель приносит белый в крайний столбец.
        $x = $sc.X + 40; $y = $sc.Y + 40; Cap-Region $x $y 360 240; Check 'Источник — область' ([bool](ByName 'Источник: Область' 3))
        $reference = Cap-Grab $x $y 360 240; $png = Cap-NewPicture { Cap-Mode 'ShotRegion'; Cap-Select $x $y 360 240 }
        Check 'PNG области сохранён' ([bool]$png)
        if ($png) {
            Check 'PNG ровно 360 × 240' ($png.Width -eq 360 -and $png.Height -eq 240) "$($png.Width) × $($png.Height)"
            $diff = [CaptureCheckNative]::Diff($png, $reference, 2)
            Check 'PNG совпадает с экраном пиксель в пиксель' ($diff -eq 0) "различаются $diff"
            $left = [CaptureCheckNative]::Other($png, 0, 0, 1, 240, 0x4682B4, 4)
            $right = [CaptureCheckNative]::Other($png, 359, 0, 1, 240, 0x8FBC8F, 4)
            Check 'Крайние столбцы — цвет крайних клеток' ($left -eq 0 -and $right -eq 0) "чужих: слева $left, справа $right"
            $png.Save("$($out.FullName)\A04-область.png")
        }
        $reference.Dispose()

        Cap-Record; Start-Sleep -Milliseconds 1200; Press-Id 'Draw'; Press-Id 'InkArrow'; Drag ($sc.X + 245) ($sc.Y + 160) ($sc.X + 385) ($sc.Y + 160)
        Start-Sleep -Milliseconds 600; $png = Cap-NewPicture { Press-Id 'Camera' }; Check 'Кадр с пером сохранён в PNG' ([bool]$png)
        if ($png) {
            $ink = [CaptureCheckNative]::Other($png, 265, 119, 30, 2, 0xFFDF88, 12)
            $near = [CaptureCheckNative]::Other($png, 75, 119, 30, 2, 0x4682B4, 4)
            Check 'PNG: стрелка в клетке 2, клетка 1 чистая' ($png.Width -eq 360 -and $ink -eq 0 -and $near -eq 0) "не цвета пера $ink, в соседней чужих $near"
            $png.Save("$($out.FullName)\A04-перо.png")
        }
        Start-Sleep 1; Press-Id 'Draw'; [void][Native]::SetCursorPos($sc.X + 300, $sc.Y + 220); Start-Sleep -Milliseconds 300
        [Native]::Press(); Start-Sleep -Milliseconds 60; [Native]::Release(); Start-Sleep -Milliseconds 900
        [void][Native]::SetCursorPos(1880, 1000); Start-Sleep -Milliseconds 300; $file = Cap-Stop 'Область с пером'
        $r = Cap-Probe $file @((Cap-A 0 0 1 240 '4682B4'), (Cap-A 359 0 1 240 '8FBC8F'), (Cap-A 0 0 170 1 '4682B4'),
            (Cap-A 190 239 170 1 '8FBC8F'), (Cap-A 175 10 10 220 'FFFFFF'), (Cap-A 75 119 30 2 '4682B4'),
            (Cap-A 265 119 30 2 'FFDF88' 35), (Cap-A 241 179 2 3 'FFDF88' 55)) @('--frame', "2.5,$($out.FullName)\A04-кадр-ролика.png")
        Check 'Ролик области 360 × 240' ($r.width -eq 360 -and $r.height -eq 240) "$($r.width) × $($r.height)"
        $names = 'левый край', 'правый край', 'верхний край', 'нижний край', 'белый промежуток на своём месте', 'соседняя клетка без пера'
        for ($i = 0; $i -lt 6; $i++) { Cap-Always "Ролик: $($names[$i])" $r $i }; $arrow = $r.areas[6]
        Check 'Ролик: стрелка появилась в клетке 2' ($arrow.match -ge 15 -and $arrow.miss -gt 0) "с пером $($arrow.match) кадров с $($arrow.firstMatch) с, без пера $($arrow.miss)"
        $ring = $r.areas[7]
        Check 'Ролик: клик отмечен в той же клетке, где щёлкнули' ($ring.match -ge 1 -and $ring.match -le 15) "кадров с кольцом $($ring.match), с $($ring.firstMatch) с"
    }
}

# Все виды снимка подряд: каждая подтверждённая команда даёт свой кадр, отменённая — ничего.
function Cap-ShotSet($sc, $reference, [string]$phase, [bool]$paused) {
    $start = (Pictures).Count
    $sets = @(
        @{ n = 'текущий кадр'; act = { Cap-Mode 'ShotCurrent' }; w = 1400; h = 900; x = $sc.X + 60 - 200; y = $sc.Y + 60 - 120 },
        @{ n = 'весь экран'; act = { Cap-Mode 'ShotMonitor' }; w = 1920; h = 1080; x = $sc.X + 60; y = $sc.Y + 60 },
        @{ n = 'окно'; act = { Cap-Mode 'ShotWindow'; [void](Use-Element (WaitFor { Search-Like 'SourceWindow' '*Тестовая сцена*' } 10)) }
            w = $sc.FW; h = $sc.FH; x = $sc.OX + 60; y = $sc.OY + 60 },
        @{ n = 'новая область'; act = { Cap-Mode 'ShotRegion'; Cap-Select ($sc.X + 40) ($sc.Y + 40) 360 240 }; w = 360; h = 240 },
        @{ n = 'прежняя область'; act = { Cap-Mode 'ShotLastRegion'; [void][Native]::SetCursorPos(1880, 1000) }; w = 360; h = 240 })
    foreach ($set in $sets) {
        $png = Cap-NewPicture $set.act; $ok = $false; $detail = 'нет файла'
        if ($png) {
            $wrong = if ($set.ContainsKey('x')) { [CaptureCheckNative]::Other($png, $set.x, $set.y, 40, 40, 0x4682B4, 4) }
                     else { [CaptureCheckNative]::Diff($png, $reference, 2) }
            $ok = $png.Width -eq $set.w -and $png.Height -eq $set.h -and $wrong -eq 0
            $detail = "$($png.Width) × $($png.Height), чужих пикселей $wrong"; $png.Dispose()
        }
        Check "${phase}: $($set.n) — верный кадр" $ok $detail
        if ($paused) { Check "${phase}: после снимка пауза осталась" ([bool](ById 'Resume' 3)) }
    }
    Cap-Mode 'ShotRegion'; $opened = [bool](WaitFor { Cap-Overlay } 8); Start-Sleep -Milliseconds 300
    Drag ($sc.X + 500) ($sc.Y + 300) ($sc.X + 900) ($sc.Y + 560)
    Start-Sleep -Milliseconds 1200   # затемнение держится достаточно долго, чтобы попасть в ролик, если не исключено
    Keys '{ESC}'; Keys '{ESC}'; Check "${phase}: выделение отменено клавишей Esc" ($opened -and [bool](WaitFor { -not (Cap-Overlay) } 5))
    [void][Native]::SetCursorPos(1880, 1000); Start-Sleep 1; $added = (Pictures).Count - $start
    Check "${phase}: пять команд — пять PNG, отмена ничего не добавила" ($added -eq 5) "добавлено $added"
}

Section 'A07 · Снимки без остановки видео' {
    Cap-Run 'A07' {
        Cap-App 'a07' $false @{ audio = @{ speaker = $true } }; $sc = Cap-Scene; [void][Native]::SetCursorPos(1880, 1000)
        # Видео пишет область экрана: в неё попали бы затемнение и рамка, а кадры отличаются размером от остальных.
        Cap-Region 200 120 1400 900; $reference = Cap-Grab ($sc.X + 40) ($sc.Y + 40) 360 240; Cap-ShotSet $sc $reference 'В ожидании' $false
        Start-Tone 440; Cap-Record; $clock = [Diagnostics.Stopwatch]::StartNew(); Start-Sleep 1; Cap-ShotSet $sc $reference 'При записи' $false
        Check 'После снимков запись идёт' ([bool](ById 'Pause' 3)); $live = $clock.Elapsed.TotalSeconds; Press-Id 'Pause'; $clock.Restart()
        Check 'Ручная пауза включена' ([bool](ById 'Resume' 5)); Cap-ShotSet $sc $reference 'На паузе' $true; Shot 'A07-пауза-после-снимков'
        $held = $clock.Elapsed.TotalSeconds; Press-Id 'Resume'; $clock.Restart(); Start-Sleep -Milliseconds 1500; $live += $clock.Elapsed.TotalSeconds
        $file = Cap-Stop 'Запись со снимками'; Stop-Tone; $reference.Dispose(); $ox = $sc.X - 200; $oy = $sc.Y - 120
        $r = Cap-Probe $file @((Cap-A ($ox + 60) ($oy + 60) 130 200 '4682B4'), (Cap-A ($ox + 1000) ($oy + 60) 130 200 'F4A460'),
            (Cap-A ($ox + 320) ($oy + 560) 200 60 'FFFFFF')) @('--tone', '440')
        Cap-Always 'Ролик: клетка 1 без затемнения и чужих окон' $r 0; Cap-Always 'Ролик: клетка 6 без затемнения и чужих окон' $r 1
        Cap-Always 'Ролик: белое поле без затемнения' $r 2
        Check 'Ролик без остановки' ($r.frames -gt 100 -and $r.maxGap -le 0.5) "наибольший разрыв $($r.maxGap) с, кадров $($r.frames)"
        Check 'Снимки на паузе в ролик не вошли' ($held -gt 5 -and [Math]::Abs($r.duration - $live) -lt 2) "файл $($r.duration) с, запись $([Math]::Round($live, 2)) с, пауза $([Math]::Round($held, 2)) с"
        $tone = @($r.tones.'440'); $middle = @(if ($tone.Count -gt 20) { $tone[5..($tone.Count - 6)] })
        $silent = @($middle | Where-Object { $_ -lt 0.02 }).Count
        Check 'Звук без разрывов' ($r.audio -and $middle.Count -gt 50 -and $silent -eq 0) "тихих отрезков $silent из $($middle.Count)"
    }
}

Section 'A09 · Маска при перемещении и изменении размера' {
    Cap-Run 'A09' {
        Cap-App 'a09' $true; $sc = Cap-Scene; $outer = [CaptureCheckNative]::Outer($sc.Handle)
        try {
            Pick-Scene; Draw-Mask; Shot 'A09-редактор-масок'; Press-Id 'MaskApply'; Check 'Щит показывает маску' ([bool](ById 'Masks' 5))
            [void][Native]::SetCursorPos(1880, 1000); Cap-Record; $clock = [Diagnostics.Stopwatch]::StartNew(); Start-Sleep -Milliseconds 1500
            [Native]::Place($sc.Handle, $outer[0] + 180, $outer[1] + 90, 0, 0); Start-Sleep 2
            Check 'Перемещение окна не останавливает запись' ([bool](ById 'Pause' 2) -and -not (ById 'Attention' 0.3))
            $live = $clock.Elapsed.TotalSeconds; [Native]::Place($sc.Handle, $outer[0] + 180, $outer[1] + 90, $outer[2] - 100, $outer[3] - 60)
            $clock.Restart(); $attention = ById 'Attention' 6
            Check 'Изменение размера останавливает запись' ([bool]$attention -and -not (ById 'Pause' 0.3)) $(if ($attention) { $attention.Current.Name })
            $action = ById 'AttentionAction' 5
            Check 'Предложено проверить маски' ($action -and $action.Current.Name -eq 'Проверить маски') $(if ($action) { $action.Current.Name })
            Shot 'A09-пауза-проверки'; Start-Sleep 3; Press-Id 'AttentionAction'
            Check 'Редактор масок открылся на новом кадре' ([bool](ById 'MaskApply' 10)); Start-Sleep 1; Shot 'A09-повторная-проверка'
            Press-Id 'MaskApply'; Start-Sleep 1; $action = ById 'AttentionAction' 5
            Check 'После проверки запись ждёт «Продолжить»' ($action -and $action.Current.Name -eq 'Продолжить' -and -not (ById 'Pause' 0.3))
            $held = $clock.Elapsed.TotalSeconds; Press-Id 'AttentionAction'; $clock.Restart(); Check 'Запись продолжена' ([bool](ById 'Pause' 5))
            Start-Sleep -Milliseconds 2500; $live += $clock.Elapsed.TotalSeconds; $file = Cap-Stop 'Запись с маской'
            Check 'Карточка результата показана' ([bool](ById 'CardTitle-saved' 10))
            # Окно уменьшено на 100 × 60: в прежнем кадре ролика оно стоит по центру, сдвиг (50, 30).
            # Участки лежат внутри кода и клетки 1 и до, и после сдвига.
            $code = Cap-A ($sc.OX + 100) ($sc.OY + 355) 440 40 '1C2B2A'; $cell = Cap-A ($sc.OX + 100) ($sc.OY + 80) 100 170 '4682B4'
            $r = Cap-Probe $file @($code, $cell) @('--frame', "1.0,$($out.FullName)\A09-кадр-до.png",
                '--frame', "$([Math]::Round($live - 0.8, 1)),$($out.FullName)\A09-кадр-после.png")
            Cap-Always 'Код закрыт плашкой на каждом кадре' $r 0; Cap-Always 'Ролик действительно показывает сцену' $r 1
            Check 'Во время паузы проверки кадры не добавлялись' ($held -gt 3.5 -and $r.duration -lt $live + 1.5 -and $r.duration -gt $live - 2) "файл $($r.duration) с, запись $([Math]::Round($live, 2)) с, пауза $([Math]::Round($held, 2)) с"
            $image = ByName 'Миниатюра' 5; Check 'У карточки есть обложка' ([bool]$image)
            if ($image) {
                $box = $image.Current.BoundingRectangle; $view = Cap-Grab ([int]$box.X) ([int]$box.Y) ([int]$box.Width) ([int]$box.Height)
                $under = [CaptureCheckNative]::Other($view, [int]($view.Width * ($sc.OX + 300) / $sc.FW), [int]($view.Height * ($sc.OY + 370) / $sc.FH), 20, 4, 0x1C2B2A, 24)
                $open = [CaptureCheckNative]::Other($view, [int]($view.Width * ($sc.OX + 110) / $sc.FW), [int]($view.Height * ($sc.OY + 150) / $sc.FH), 8, 8, 0x4682B4, 24)
                Check 'Обложка: код закрыт, сцена видна' ($under -eq 0 -and $open -eq 0) "не плашка $under, не клетка $open, $($view.Width) × $($view.Height)"
                $view.Save("$($out.FullName)\A09-обложка.png"); $view.Dispose()
            }
            $stray = @(Get-ChildItem $script:Data -Recurse -Include *.png, *.jpg, *.bmp -ErrorAction SilentlyContinue)
            Check 'Отдельных файлов обложек и кадров в данных программы нет' ($stray.Count -eq 0) ($stray.Name -join ', ')
        }
        finally { [Native]::Place($sc.Handle, $outer[0], $outer[1], $outer[2], $outer[3]) }
    }
}

# До подтверждения: ни файла, ни строки истории, ни изменения буфера.
function Cap-NoLeak([string]$label) {
    Start-Sleep -Milliseconds 1500; $files = @(Get-ChildItem $script:Data -Recurse -Filter *.png -ErrorAction SilentlyContinue).Count
    $history = "$($script:Data)\history.json"; $listed = (Test-Path $history) -and [bool](Select-String -Path $history -Pattern '\.png' -Quiet)
    $text = [System.Windows.Forms.Clipboard]::GetText()
    $ok = $files -eq 0 -and -not $listed -and $text -eq 'sk-a10' -and -not [System.Windows.Forms.Clipboard]::ContainsImage()
    Check "${label}: нет PNG и строки истории, буфер не тронут" $ok "PNG $files, в истории $listed, буфер «$text»"
}
function Cap-AskShot {
    Cap-Mode 'ShotMonitor'; $title = Card-Title 'review' 10
    Check 'Снимок экрана при маске на окне требует проверки' ($title -like '*Маски нужно проверить заново') $title
}

Section 'A10 · Снимок экрана при маске на окне' {
    Cap-Run 'A10' {
        Cap-App 'a10' $true @{ shots = @{ copyToClipboard = $true } }; $sc = Cap-Scene; Pick-Scene; Draw-Mask; Press-Id 'MaskApply'
        [void][Native]::SetCursorPos(1880, 1000); Cap-Record; $clock = [Diagnostics.Stopwatch]::StartNew(); Start-Sleep 1
        [System.Windows.Forms.Clipboard]::SetText('sk-a10')

        Cap-AskShot; Cap-NoLeak 'Запрос'; Press-Id 'CardAction-review-1'
        Check 'Снимок удалён по команде' ([bool](WaitFor { -not (ById 'CardTitle-review' 0.2) } 5)); Cap-NoLeak 'Удаление'

        Cap-AskShot; Press-Id 'CardAction-review-0'; Check 'Редактор проверки открылся' ([bool](ById 'ShotCanvas' 10)); Start-Sleep 1
        $save = ById 'ShotSave'; $copy = ById 'ShotCopy'
        Check 'Без проверки нельзя сохранить и скопировать' ($save -and $copy -and -not $save.Current.IsEnabled -and -not $copy.Current.IsEnabled)
        # Фокус на кнопке масштаба отдаёт окну ввод; отказ в строке состояния доказывает, что сочетание дошло.
        (ById 'ShotZoomFit').SetFocus(); Start-Sleep -Milliseconds 300; Keys '^s'; Keys '^c'; $status = (ById 'ShotStatus').Current.Name
        Check 'Ctrl+S и Ctrl+C получают отказ' ($status -like 'Сначала*') $status; Shot 'A10-проверка-без-подтверждения'
        Cap-NoLeak 'Открытая проверка'; $canvasId = New-Object System.Windows.Automation.PropertyCondition $UIA::AutomationIdProperty, 'ShotCanvas'
        $editor = Roots | Where-Object { $_.FindFirst($Descendants, $canvasId) } | Select-Object -First 1
        $editor.GetCurrentPattern([System.Windows.Automation.WindowPattern]::Pattern).Close(); Start-Sleep -Milliseconds 700
        $yes = New-Object System.Windows.Automation.PropertyCondition $UIA::AutomationIdProperty, 'PrimaryButton'
        $button = WaitFor { $editor.FindFirst($Descendants, $yes) } 5; Check 'Закрытие без сохранения спрашивает' ([bool]$button)
        [void](Use-Element $button); Check 'Проверка отменена' ([bool](WaitFor { -not (ById 'ShotCanvas' 0.2) } 5)); Cap-NoLeak 'Отмена'

        Cap-AskShot; Press-Id 'CardAction-review-0'; $canvas = ById 'ShotCanvas' 10; Start-Sleep 1; $c = $canvas.Current.BoundingRectangle
        # Снимок 1920 × 1080 вписан в холст с полем 12 и стоит по центру.
        $k = [Math]::Min([Math]::Min(($c.Width - 24) / 1920, ($c.Height - 24) / 1080), 1.0)
        $x = $c.X + ($c.Width - 1920 * $k) / 2; $y = $c.Y + ($c.Height - 1080 * $k) / 2
        Drag ($x + ($sc.X + 20) * $k) ($y + ($sc.Y + 305) * $k) ($x + ($sc.X + 620) * $k) ($y + ($sc.Y + 415) * $k)
        Check '«Проверено» доступно после плашки' ([bool](WaitFor { (ById 'ShotReviewed' 0.2).Current.IsEnabled } 8))
        Check 'До отметки сохранение закрыто' (-not (ById 'ShotSave').Current.IsEnabled); Cap-NoLeak 'Плашка без отметки'; Press-Id 'ShotReviewed'
        Check 'После отметки сохранение доступно' ([bool](WaitFor { (ById 'ShotSave' 0.2).Current.IsEnabled } 8)); Shot 'A10-перед-сохранением'
        $png = Cap-NewPicture { Press-Id 'ShotSave' }; Check 'После подтверждения PNG сохранён' ([bool]$png)
        if ($png) {
            $under = [CaptureCheckNative]::Other($png, $sc.X + 40, $sc.Y + 320, 560, 80, 0x1C2B2A, 2)
            $open = [CaptureCheckNative]::Other($png, $sc.X + 60, $sc.Y + 100, 40, 40, 0x4682B4, 4)
            Check 'PNG: код закрыт целиком, сцена видна' ($png.Width -eq 1920 -and $under -eq 0 -and $open -eq 0) "не плашка $under, не клетка $open"
            $png.Save("$($out.FullName)\A10-сохранённый.png"); $clip = WaitFor { [System.Windows.Forms.Clipboard]::GetImage() } 8
            $wrong = if ($clip) { [CaptureCheckNative]::Diff((New-Object System.Drawing.Bitmap $clip), $png, 0) }
            Check 'В буфере тот же проверенный вариант' ($clip -and $wrong -eq 0) "различаются $wrong"
        }
        Check 'Запись всё это время шла' ([bool](ById 'Pause' 3)); $live = $clock.Elapsed.TotalSeconds; $file = Cap-Stop 'Запись при проверке снимка'
        $r = Cap-Probe $file @((Cap-A ($sc.OX + 100) ($sc.OY + 355) 440 40 '1C2B2A')); Cap-Always 'Ролик: код закрыт на каждом кадре' $r 0
        Check 'Ролик не прерывался' ($r.maxGap -le 0.5 -and [Math]::Abs($r.duration - $live) -lt 2) "разрыв $($r.maxGap) с, файл $($r.duration) с, запись $([Math]::Round($live, 2)) с"
    }
}

Section 'A11 · Курсор, ореол, клики и сочетания по отдельности' {
    Cap-Run 'A11' {
        $typing = $null; $n = 0
        foreach ($mode in 'нет', 'курсор', 'ореол', 'клики', 'сочетания') {
            $pointer = @{ showCursor = $mode -eq 'курсор'; halo = $mode -eq 'ореол'; clicks = $mode -eq 'клики'
                shortcuts = $mode -eq 'сочетания'; allowedShortcuts = @('ctrl+c'); haloSize = 80; haloOpacity = 90 }
            $n++; Cap-App "a11-$n" $false @{ pointer = $pointer; reducedMotion = 1 }; $sc = Cap-Scene; Pick-Scene
            # Чужое окно с полем ввода лежит поверх сцены: сюда печатают и щёлкают мимо источника.
            if (-not $typing) { $typing = Cap-Form 0xFFFFFF ($sc.X + 700) ($sc.Y + 470) 420 140 $true -Field }
            [void][Native]::SetCursorPos($sc.X + 1075, $sc.Y + 150)
            $flags = WaitFor { if ([CaptureCheckNative]::CursorFlags() -eq 1) { 1 } } 2
            if ($flags -ne 1) { Unchecked "A11 ${mode}: курсор на экране" "Windows без мыши прячет курсор, флаги $([CaptureCheckNative]::CursorFlags())" }
            Cap-Record; $clock = [Diagnostics.Stopwatch]::StartNew(); Start-Sleep -Milliseconds 1500
            # Щелчок и ввод в чужом окне: в ролике окна их быть не должно.
            [void][Native]::SetCursorPos($sc.X + 900, $sc.Y + 540); Start-Sleep -Milliseconds 200
            [Native]::Press(); Start-Sleep -Milliseconds 60; [Native]::Release(); Start-Sleep -Milliseconds 500
            Check "A11 ${mode}: ввод идёт в чужое окно" ([CaptureCheckNative]::ActiveOwner() -eq $typing.Id)
            Keys 'parol 4815162342'; [CaptureCheckNative]::CtrlChord(0x43); Start-Sleep -Milliseconds 500
            [void][Native]::SetCursorPos($sc.X + 125, $sc.Y + 160); Start-Sleep -Milliseconds 300; $tap = $clock.Elapsed.TotalSeconds
            [Native]::Press(); Start-Sleep -Milliseconds 60; [Native]::Release(); Start-Sleep -Milliseconds 1200
            Check "A11 ${mode}: после щелчка ввод вернулся в сцену" ([CaptureCheckNative]::ActiveOwner() -eq $scene.Id)
            [CaptureCheckNative]::CtrlChord(0x41); Start-Sleep -Milliseconds 1800   # сочетание не разрешено
            $sent = $clock.Elapsed.TotalSeconds; [CaptureCheckNative]::CtrlChord(0x43); Start-Sleep -Milliseconds 1800
            $stopped = $clock.Elapsed.TotalSeconds; $file = Cap-Stop "A11 $mode"; $cx = $sc.OX + 1075; $cy = $sc.OY + 150
            $r = Cap-Probe $file @(
                (Cap-A $cx $cy 12 18 'F4A460'), (Cap-A ($cx - 24) ($cy - 6) 8 8 'F4A460'),                 # 0 курсор, 1 ореол
                (Cap-A ($sc.OX + 106) ($sc.OY + 159) 3 3 '4682B4'), (Cap-A 19 ($sc.FH - 50) 8 22 'FFFFFF'),  # 2 клик, 3 подсказка
                (Cap-A $cx $cy 12 18 'FED984' 28), (Cap-A ($cx - 24) ($cy - 6) 8 8 'FED984' 28),            # 4, 5 цвет ореола
                (Cap-A ($sc.OX + 106) ($sc.OY + 159) 2 3 'FFDF88' 55), (Cap-A 19 ($sc.FH - 50) 8 22 '374444' 28),  # 6 кольцо, 7 плашка
                (Cap-A ($sc.OX + 881) ($sc.OY + 539) 2 3 'FFDF88' 55))                                      # 8 кольцо в чужом окне
            $v = $r.areas
            # Время в ролике отсчитывается от его конца: начало записи и секундомер расходятся.
            $tapAt = $r.duration - ($stopped - $tap); $sentAt = $r.duration - ($stopped - $sent)
            $at = switch ($mode) { 'клики' { $v[6].firstMatch } 'сочетания' { $v[7].firstMatch + 0.4 } default { 0.8 } }
            [void](Probe $file @('--frame', "$([Math]::Round($at, 2)),$($out.FullName)\A11-$mode.png"))
            if ($flags -ne 1 -and ($mode -eq 'курсор' -or $mode -eq 'ореол')) {
                Unchecked "A11 ${mode}: вид в ролике" 'нужен компьютер с мышью'
            } elseif ($mode -eq 'курсор') {
                Check 'Курсор виден там, где стоит, и уходит вместе с мышью' ($v[0].miss -ge 20 -and $v[0].match -ge 10) "под курсором $($v[0].miss) кадров, без него $($v[0].match)"
            } elseif ($mode -eq 'ореол') {
                Check 'Ореол виден вокруг указателя без стрелки' ($v[4].match -ge 20 -and $v[5].match -ge 20) "в центре $($v[4].match), сбоку $($v[5].match) кадров"
                Check 'Ореол уходит вместе с мышью' ($v[1].match -ge 10) "без ореола $($v[1].match) кадров"
            }
            if ($mode -ne 'курсор' -and $mode -ne 'ореол') { Cap-Always "A11 ${mode}: курсора нет" $r 0 }
            if ($mode -ne 'ореол') { Cap-Always "A11 ${mode}: ореола нет" $r 1 }
            if ($mode -eq 'клики') {
                Check 'Кольцо клика появляется после щелчка и гаснет' ($v[6].match -ge 1 -and $v[6].match -le 15 -and $v[6].firstMatch -ge $tapAt - 0.8) "кадров $($v[6].match), с $($v[6].firstMatch) с, щелчок около $([Math]::Round($tapAt, 2)) с"
                Check 'Щелчок по чужому окну не отмечен' ($r.frames -gt 30 -and $v[8].match -eq 0) "кадров с кольцом $($v[8].match)"
            } elseif ($mode -ne 'ореол') { Cap-Always "A11 ${mode}: кольца клика нет" $r 2 }
            if ($mode -eq 'сочетания') {
                # Подсказка держится 1,5 с: лишняя (текст, чужой Ctrl+C, Ctrl+A) дала бы больше кадров или раннее начало.
                Check 'Показано только разрешённое сочетание в своём окне' ($v[7].match -ge 15 -and $v[7].match -le 48 -and $v[7].firstMatch -ge $sentAt - 0.8) "плашка $($v[7].match) кадров с $($v[7].firstMatch) с, разрешённое Ctrl+C около $([Math]::Round($sentAt, 2)) с"
            } else { Cap-Always "A11 ${mode}: подсказки сочетания нет" $r 3 }
            Stop-App
        }
    }
}
