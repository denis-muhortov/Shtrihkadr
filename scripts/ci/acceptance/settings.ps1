# Приёмка A01, A08, A16, A19, A20: запуск, палитра, клавиатура, доступность, папки, настройки, редакторы.
# Подключается из ui-acceptance.ps1. Пиксели экрана читаются, поэтому окна программы видны в захвате.
Add-Type -ReferencedAssemblies System.Drawing @'
using System; using System.Drawing; using System.Drawing.Imaging; using System.Runtime.InteropServices;
public static class SkAcceptSettings {
    [DllImport("user32.dll")] public static extern int GetWindowLong(IntPtr window, int index);
    [DllImport("user32.dll")] public static extern bool RegisterHotKey(IntPtr window, int id, uint mods, uint key);
    [DllImport("user32.dll")] public static extern bool UnregisterHotKey(IntPtr window, int id);
    [DllImport("user32.dll")] static extern int GetSysColor(int index);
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
    public static int Dark(int[] a) { int n = 0; foreach (var p in a) if (((p >> 16) & 255) + ((p >> 8) & 255) + (p & 255) < 300) n++; return n; }
}
'@

$stExe = Join-Path (Get-Location).Path 'build\bin\Release\Shtrihkadr\Shtrihkadr.exe'
$stYellow = 0xFFDF88  # цвет пера по умолчанию

# Чистые данные и ни одной прежней копии программы: иначе второй запуск только покажет старую.
function St-Start([string]$name, [hashtable]$more = @{}, [string]$arguments = '') {
    Get-Process Shtrihkadr -ErrorAction SilentlyContinue | Stop-Process -Force
    [void](WaitFor { -not (Get-Process Shtrihkadr -ErrorAction SilentlyContinue) } 5)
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
function St-Focused { [System.Windows.Automation.AutomationElement]::FocusedElement.Current.AutomationId }
function St-Focus([string]$id) { for ($i = 0; $i -lt 12 -and (St-Focused) -ne $id; $i++) { Keys '{TAB}' } }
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
function St-Offscreen([string[]]$ids) {
    $w = [System.Windows.Forms.Screen]::PrimaryScreen.WorkingArea
    @(foreach ($id in $ids) {
        $e = ById $id 3; if ($e) { $r = $e.Current.BoundingRectangle }
        if (-not $e -or $r.Width -le 0 -or $r.Left -lt $w.Left -or $r.Top -lt $w.Top -or $r.Right -gt $w.Right -or $r.Bottom -gt $w.Bottom) { $id }
    }) -join ', '
}

# Крупный текст и контраст: всё нужное на экране, «Стоп» нажимается настоящим щелчком.
function St-Tour([string]$tag) {
    function St-Visible([string]$what, [string[]]$ids) { $lost = St-Offscreen $ids; Check "A16 $tag`: $what целиком на экране" (-not $lost) $lost }
    Pick-Scene; St-Visible 'панель' 'Source', 'Microphone', 'Speaker', 'Record', 'Camera', 'CameraModes', 'More'; Shot "A16-$tag-панель"
    Press-Id 'Source'; Press-Id 'SourceTabWindow'; Start-Sleep -Milliseconds 700
    St-Visible 'выбор источника' 'SourceTabScreen', 'SourceTabWindow', 'SourceTabRegion', 'SourceSummary'; Shot "A16-$tag-источник"; Keys '{ESC}'
    St-Settings 'SettingsNavKeys'; St-Visible 'настройки' 'SettingsTitle', 'SettingsNavData', 'SettingsHotkeystartRecordingChange'
    Shot "A16-$tag-настройки"; St-Close '*Настройки*'; $known = St-Known $script:Files '*.mp4'; Press-Id 'Record'
    Check "A16 $tag`: запись началась" ([bool](ById 'Stop' 10)); Press-Id 'Draw'; St-Visible 'палитра' 'InkPen', 'InkUndo', 'InkClear'; Shot "A16-$tag-палитра"
    Press-Id 'Draw'; St-Visible 'кнопка «Стоп»' 'Stop'; Shot "A16-$tag-стоп"; $stop = ById 'Stop'
    if ($stop) { $r = $stop.Current.BoundingRectangle; St-Mouse ($r.X + $r.Width / 2) ($r.Y + $r.Height / 2) }
    Check "A16 $tag`: щелчок по «Стоп» сохраняет запись" ([bool](St-New $script:Files '*.mp4' $known 30)); [void](ById 'Record' 20)
}

Section 'A01 · Запуск при входе и автозапуск' {
    $run = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run'; $prior = (Get-ItemProperty $run -ErrorAction SilentlyContinue).Shtrihkadr
    $store = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\CapabilityAccessManager\ConsentStore\microphone\NonPackaged\' + $stExe.Replace('\', '#')
    function St-Mic { [string](Get-ItemProperty $store -ErrorAction SilentlyContinue).LastUsedTimeStart }
    try {
        $before = St-Mic; $r = Scene-Rect; St-Mouse ($r.X + 900) ($r.Y + 600); $sceneHandle = [IntPtr]$sceneWindow.Current.NativeWindowHandle
        Check 'До запуска фокус у окна сцены' ([Native]::GetForegroundWindow() -eq $sceneHandle)
        St-Start 'a01' @{ audio = @{ rememberMicrophone = $true; microphone = $true } } '--login'; Start-Sleep 2
        Check 'Фокус после --login остался у окна сцены' ([Native]::GetForegroundWindow() -eq $sceneHandle); $panels = @(St-Root 'Record')
        Check 'Панель появилась один раз' ($panels.Count -eq 1) "окон с кнопкой записи: $($panels.Count)"
        $style = [SkAcceptSettings]::GetWindowLong([IntPtr]$panels[0].Current.NativeWindowHandle, -20)
        Check 'Панель поверх обычных окон (WS_EX_TOPMOST)' (($style -band 8) -ne 0) ('exstyle {0:X}' -f $style)
        Check 'Запись не идёт, файлов нет' ((-not (ById 'Stop' 0.5)) -and (Videos).Count -eq 0 -and (Pictures).Count -eq 0); $atLogin = St-Mic; Shot 'A01-вход'
        Press-Id 'More'; Press-Id 'MoreHide'; Check 'Панель скрыта' ([bool](WaitFor { -not (ById 'Record' 0.2) } 5)); $second = Start-Process $stExe -PassThru
        Check 'Второй запуск завершается сам' ($second.WaitForExit(15000)); $count = @(Get-Process Shtrihkadr -ErrorAction SilentlyContinue).Count
        Check 'Второй процесс не остаётся' ($count -eq 1) "процессов: $count"; Check 'Второй запуск возвращает панель' ([bool](ById 'Record' 8))

        St-Settings 'SettingsNavGeneral'; $toggle = ById 'SettingsAutostart' 8
        Check 'Переключатель автозапуска доступен' ([bool](WaitFor { $toggle.Current.IsEnabled } 8))
        $flip = $toggle.GetCurrentPattern([System.Windows.Automation.TogglePattern]::Pattern)
        if ("$($flip.Current.ToggleState)" -eq 'On') { $flip.Toggle(); Start-Sleep 1 }; $flip.Toggle()
        $value = WaitFor { (Get-ItemProperty $run -ErrorAction SilentlyContinue).Shtrihkadr } 8
        Check 'Включение пишет Run с --login' ($value -eq "`"$stExe`" --login") "$value"; Shot 'A01-автозапуск'; [void](WaitFor { $toggle.Current.IsEnabled } 8)
        $flip.Toggle(); Check 'Выключение убирает значение Run' ([bool](WaitFor { -not (Get-ItemProperty $run -ErrorAction SilentlyContinue).Shtrihkadr } 8))
        St-Close '*Настройки*'
        # Проверка самого способа: при записи с микрофоном реестр обязан отметить доступ.
        Pick-Scene; [void](St-Record $script:Files); $recorded = WaitFor { $now = St-Mic; if ($now -and $now -ne $atLogin) { $now } } 8
        Check 'Реестр отмечает микрофон во время записи' ([bool]$recorded) 'без этого следующая проверка пуста'
        Check 'При --login микрофон не открывался' ([bool]$recorded -and $atLogin -eq $before) "до «$before», после входа «$atLogin»"; Stop-App
    } finally {
        if ($prior) { Set-ItemProperty $run -Name Shtrihkadr -Value $prior }
        else { Remove-ItemProperty $run -Name Shtrihkadr -ErrorAction SilentlyContinue }
    }
}

Section 'A08 · Палитра и рисование' {
    St-Start 'a08'; Pick-Scene
    # Участки в свободной белой части сцены: x, y от угла окна, ширина, высота.
    $areas = @{ pen = 330, 470, 150, 80; marker = 510, 485, 140, 50; top = 700, 462, 80, 16; bottom = 700, 612, 80, 16; text = 852, 470, 150, 60 }
    $r = Scene-Rect; $clean = @{}
    foreach ($k in $areas.Keys) { $a = $areas[$k]; $clean[$k] = [SkAcceptSettings]::Screen($r.X + $a[0], $r.Y + $a[1], $a[2], $a[3]) }
    function St-Ink([string]$k) {
        $a = $areas[$k]; [SkAcceptSettings]::Differ($clean[$k], [SkAcceptSettings]::Screen($r.X + $a[0], $r.Y + $a[1], $a[2], $a[3]), 24)
    }
    function St-Seen([string]$name, [string]$k, [bool]$drawn) {
        $ok = WaitFor { $n = St-Ink $k; if (($drawn -and $n -gt 30) -or (-not $drawn -and $n -le 5)) { $true } } 4
        Check $name ([bool]$ok) "отличающихся пикселей: $(St-Ink $k)"
    }
    function St-Line($x1, $y1, $x2, $y2) { Drag ($r.X + $x1) ($r.Y + $y1) ($r.X + $x2) ($r.Y + $y2) }
    Keys '^%d'; Check 'Ctrl+Alt+D включает рисование до записи' ([bool](ById 'InkPen' 8))  # пера на панели в «Готово» нет
    Start-Sleep -Milliseconds 2200  # подсказка «Esc для возврата» гаснет сама
    Press-Id 'InkPen'; St-Line 340 480 470 540; St-Seen 'Перо рисует' 'pen' $true
    Press-Id 'InkMarker'; St-Line 520 510 640 510; St-Seen 'Маркер рисует' 'marker' $true
    Press-Id 'InkRectangle'; St-Line 680 470 800 540; St-Seen 'Прямоугольник рисуется' 'top' $true; Press-Id 'InkText'
    St-Mouse ($r.X + 860) ($r.Y + 485); Keys 'ABC123'; Keys '^{ENTER}'
    St-Seen 'Текст появляется' 'text' $true; Shot 'A08-разметка'; Press-Id 'InkEraser'; St-Line 330 510 480 510; St-Seen 'Ластик стирает перо' 'pen' $false
    St-Seen 'Ластик не тронул маркер' 'marker' $true; Press-Id 'InkSelect'; St-Line 680 505 680 585
    St-Seen 'Перенос убрал фигуру с прежнего места' 'top' $false; St-Seen 'Перенос поставил фигуру на новое' 'bottom' $true; Shot 'A08-перенос'
    Press-Id 'InkUndo'; St-Seen 'Отмена возвращает на место' 'top' $true; St-Seen 'Отмена убирает с нового' 'bottom' $false
    Press-Id 'InkRedo'; St-Seen 'Повтор переносит снова' 'bottom' $true; Press-Id 'InkClear'
    foreach ($k in 'marker', 'bottom', 'text') { St-Seen "Очистка убирает участок $k" $k $false }

    $button = (Scene-Element 'Кнопка сцены').Current.BoundingRectangle
    Press-Id 'InkPen'; Drag ($button.X - 10) ($button.Y + $button.Height / 2) ($button.Right + 60) ($button.Y + $button.Height / 2); $clicks = SceneClicks
    Click-Button; Check 'При рисовании щелчок не доходит до программы' ((SceneClicks) -eq $clicks) (SceneTitle); Keys '{ESC}'
    Check 'Esc закрывает палитру' ([bool](WaitFor { -not (ById 'InkPen' 0.2) } 5)); Click-Button
    Check 'После Esc щелчок сквозь рисунок прошёл один раз' ((SceneClicks) -eq $clicks + 1) (SceneTitle); Shot 'A08-после-esc'; $video = St-Record $script:Files
    Check 'Ролик с разметкой записан' ([bool]$video); $frame = "$($out.FullName)\a08-frame.png"; Remove-Item $frame -ErrorAction SilentlyContinue
    if ($video) { [void](Probe $video.FullName '--frame', "0.8,$frame") }; $yellow = 0
    if (Test-Path $frame) {
        $bitmap = New-Object System.Drawing.Bitmap $frame
        $yellow = [SkAcceptSettings]::Like([SkAcceptSettings]::Part($bitmap, 0, 450, $bitmap.Width, $bitmap.Height - 450), $stYellow, 45); $bitmap.Dispose()
    }
    Check 'Разметка попала в ролик' ($yellow -gt 150) "жёлтых пикселей в нижней части кадра: $yellow"; Stop-App
}

Section 'A16 · Клавиатура и фокус' {
    St-Start 'a16k'; [void][Native]::SetCursorPos(5, 900); Keys '^% '; [void](WaitFor { -not (ById 'Record' 0.2) } 5); Keys '^% '; [void](ById 'Record' 5)
    Check 'После вызова панели фокус на источнике' ([bool](WaitFor { (St-Focused) -eq 'Source' } 4)) (St-Focused)
    Keys '{TAB}'; Keys '+{TAB}'  # рамку проверяем у фокуса, пришедшего с клавиатуры
    $order = 'Source', 'Microphone', 'Speaker', 'Record', 'Camera', 'CameraModes', 'More', 'Grip'; $seen = @(); $faint = @(); $left = @()
    for ($i = 0; $i -lt $order.Count; $i++) {
        $element = [System.Windows.Automation.AutomationElement]::FocusedElement; $id = $element.Current.AutomationId; $b = $element.Current.BoundingRectangle
        $seen += $id; $left += $b.X; $lit = [SkAcceptSettings]::Screen($b.X - 5, $b.Y - 5, $b.Width + 10, $b.Height + 10)
        if ($id -eq 'Record') { Shot 'A16-фокус' }; Keys '{TAB}'; $plain = [SkAcceptSettings]::Screen($b.X - 5, $b.Y - 5, $b.Width + 10, $b.Height + 10)
        $n = [SkAcceptSettings]::Differ($lit, $plain, 40); if ($n -lt 40) { $faint += "$id=$n" }
    }
    Check 'Tab обходит панель по порядку и по кругу' (($seen -join ',') -eq ($order -join ',') -and (St-Focused) -eq 'Source') ($seen -join ',')
    $sorted = @($left[0..6] | Sort-Object)
    Check 'Порядок Tab совпадает с порядком на экране' (($left[0..6] -join ',') -eq ($sorted -join ',')) ($left -join ',')
    Check 'Фокус виден на каждой кнопке' ($seen.Count -eq 8 -and $faint.Count -eq 0) ($faint -join '; ')
    $back = @(for ($i = 0; $i -lt 8; $i++) { Keys '+{TAB}'; St-Focused }); $expected = 'Grip,More,CameraModes,Camera,Record,Speaker,Microphone,Source'
    Check 'Shift+Tab идёт в обратном порядке' (($back -join ',') -eq $expected) ($back -join ','); $unnamed = @(Unnamed)
    Check 'У всех элементов панели есть имена' ($unnamed.Count -eq 0) ($unnamed -join '; ')

    St-Focus 'Microphone'; $name = { (ById 'Microphone').Current.Name }; $first = & $name; Keys ' '; $second = & $name; Keys '{ENTER}'; $third = & $name
    Check 'Пробел переключает микрофон' ($first -ne $second) "$first -> $second"
    Check 'Enter переключает микрофон обратно' ($third -eq $first) "$second -> $third"
    foreach ($case in @('More', '{ENTER}', 'MoreExit'), @('More', ' ', 'MoreExit'), @('CameraModes', '{ENTER}', 'ShotMonitor')) {
        $button, $key, $item = $case; $label = "$button, $(if ($key -eq ' ') { 'пробел' } else { 'Enter' })"; St-Focus $button; Keys $key
        Check "Меню открывается: $label" ([bool](ById $item 4)); Keys '{ESC}'; Check "Esc закрывает меню: $label" ([bool](WaitFor { -not (ById $item 0.2) } 4))
        Check "Фокус вернулся на кнопку: $label" ([bool](WaitFor { (St-Focused) -eq $button } 3)) (St-Focused)
    }
    St-Focus 'Source'; Keys '{ENTER}'; Check 'Enter открывает выбор источника' ([bool](ById 'SourceTabWindow' 6)); Keys '{ESC}'
    Check 'Esc закрывает выбор и возвращает фокус' ([bool](WaitFor { (St-Focused) -eq 'Source' } 5)) (St-Focused); Stop-App
}

Section 'A16 · Занятое сочетание' {
    $mine = [SkAcceptSettings]::RegisterHotKey([IntPtr]::Zero, 0x5151, 3, 0x52)  # Ctrl+Alt+R
    try {
        Check 'Сценарий занял Ctrl+Alt+R' $mine; St-Start 'a16h'
        Check 'О занятом сочетании сказано при запуске' ((Card-Title 'hotkeys' 8) -like '*Сочетание занято'); $text = ById 'CardText-hotkeys' 2
        Check 'Названы сочетание и команда' ([bool]($text -and $text.Current.Name -like '*Ctrl+Alt+R*Начать запись*')) "$(if ($text) { $text.Current.Name })"
        Shot 'A16-занято'; Press-Id 'CardAction-hotkeys-0'; Check 'Настройки клавиш объясняют конфликт' ([bool](ByName 'Сочетание занято' 8))
        $condition = St-Condition $UIA::NameProperty 'Сочетание занято'
        $busy = @(St-Root 'SettingsTitle' | ForEach-Object { $_.FindAll($Descendants, $condition) })
        Check 'Занятым отмечено только одно сочетание' ($busy.Count -eq 1) "отметок: $($busy.Count)"; Shot 'A16-занято-настройки'; St-Close '*Настройки*'
        Keys '^% '; Check 'Ctrl+Alt+Space работает' ([bool](WaitFor { -not (ById 'Record' 0.2) } 5)); Keys '^% '
        Check 'Ctrl+Alt+Space возвращает панель' ([bool](ById 'Record' 5)); $first = (ById 'Microphone').Current.Name; Keys '^%m'
        Check 'Ctrl+Alt+M работает' ([bool](WaitFor { (ById 'Microphone').Current.Name -ne $first } 5)); Stop-App
    } finally { [void][SkAcceptSettings]::UnregisterHotKey([IntPtr]::Zero, 0x5151) }
}

Section 'A16 · Крупный текст 150 %' {
    $key = 'HKCU:\Software\Microsoft\Accessibility'; $prior = (Get-ItemProperty $key -ErrorAction SilentlyContinue).TextScaleFactor
    try {
        Set-ItemProperty $key -Name TextScaleFactor -Value 100 -Type DWord -ErrorAction SilentlyContinue; St-Start 'a16t'; St-Settings 'SettingsNavGeneral'
        $small = (ById 'SettingsTitle').Current.BoundingRectangle.Height; St-Close '*Настройки*'; Stop-App
        if (-not (Test-Path $key)) { [void](New-Item $key -Force) }; Set-ItemProperty $key -Name TextScaleFactor -Value 150 -Type DWord; St-Again
        St-Settings 'SettingsNavGeneral'; $large = (ById 'SettingsTitle').Current.BoundingRectangle.Height; St-Close '*Настройки*'
        Check 'Крупный текст действует на программу' ($large -gt $small * 1.25) "высота заголовка $small -> $large"; St-Tour 'крупный-текст'; Stop-App
    } finally {
        if ($prior) { Set-ItemProperty $key -Name TextScaleFactor -Value $prior -Type DWord }
        else { Remove-ItemProperty $key -Name TextScaleFactor -ErrorAction SilentlyContinue }
    }
}

Section 'A16 · Контрастная тема' {
    $prior = [SkAcceptSettings]::ContrastFlags()
    try {
        [void][SkAcceptSettings]::SetContrast($prior -bor 1); Start-Sleep 4
        Check 'Контрастная тема включена в Windows' (([SkAcceptSettings]::ContrastFlags() -band 1) -eq 1); St-Start 'a16c'
        $b = @(St-Root 'Record')[0].Current.BoundingRectangle; $pixels = [SkAcceptSettings]::Screen($b.X, $b.Y, $b.Width, $b.Height)
        $base = [SkAcceptSettings]::WindowColor(); $share = [SkAcceptSettings]::Like($pixels, $base, 6) / [Math]::Max(1, $pixels.Length)
        Check 'Панель перешла на системные цвета' ($base -ne 0xFFFFFF -and $share -gt 0.4) ('цвета окна {0:X6} на панели {1:p0}' -f $base, $share); St-Tour 'контраст'; Stop-App
    } finally {
        [void][SkAcceptSettings]::SetContrast($prior); Start-Sleep 3
    }
}

Section 'A19 · Стандартные папки' {
    $videos = [Environment]::GetFolderPath('MyVideos', 'DoNotVerify'); $pictures = [Environment]::GetFolderPath('MyPictures', 'DoNotVerify')
    $moved = Join-Path $env:TEMP 'sk-a19-video'
    try {
        St-Start 'a19' @{ folders = @{ mode = 'standard' } }; Pick-Scene; $video = St-Record (Join-Path $videos 'Штрихкадр')
        Check 'Ролик в «Видео\Штрихкадр»' ([bool]$video) "$($video.FullName)"; $dir = Join-Path $pictures 'Штрихкадр'; $shot = St-Take $dir
        Check 'Снимок в «Изображения\Штрихкадр»' ([bool]$shot) "$($shot.FullName)"
        Check 'В папку данных программы ничего не легло' ((Videos).Count -eq 0 -and (Pictures).Count -eq 0); Shot 'A19-сохранено'; Stop-App
        New-Item -ItemType Directory -Force $moved | Out-Null; $code = [SkAcceptSettings]::MoveVideos($moved)
        Check 'Системная папка «Видео» переназначена' ($code -eq 0) ('HRESULT {0:X8}' -f $code); St-Again; Pick-Scene
        $video = St-Record (Join-Path $moved 'Штрихкадр'); Check 'Ролик пошёл в переназначенную «Видео»' ([bool]$video) "$($video.FullName)"; Stop-App
    } finally {
        [void][SkAcceptSettings]::MoveVideos($videos); Remove-Item $moved -Recurse -Force -ErrorAction SilentlyContinue
    }
}

Section 'A20 · Общая и раздельные папки' {
    $base = Join-Path $env:TEMP 'sk-a20'; Remove-Item $base -Recurse -Force -ErrorAction SilentlyContinue
    $shared, $videos, $shots, $disk = 'общая', 'ролики', 'снимки', 'диск' | ForEach-Object { (New-Item -ItemType Directory -Force "$base\$_").FullName }
    $letter = 'QRSTUVWXYZ'.ToCharArray() | Where-Object { -not (Test-Path "${_}:\") } | Select-Object -First 1
    $standard = Join-Path ([Environment]::GetFolderPath('MyPictures', 'DoNotVerify')) 'Штрихкадр'
    function St-Listing { (@(Get-ChildItem $shared -File | Sort-Object Name | ForEach-Object { "$($_.Name):$($_.Length)" })) -join ';' }
    try {
        St-Start 'a20' @{ folders = @{ mode = 'shared'; shared = $shared } }; Pick-Scene; Check 'Общая папка принимает ролик' ([bool](St-Record $shared))
        Check 'Общая папка принимает снимок' ([bool](St-Take $shared)); $old = St-Listing; St-Settings 'SettingsNavStorage'; $combo = ById 'SettingsFolderMode'
        $combo.GetCurrentPattern([System.Windows.Automation.ExpandCollapsePattern]::Pattern).Expand()
        $condition = New-Object System.Windows.Automation.AndCondition (St-Condition $UIA::NameProperty 'Отдельные папки'),
            (St-Condition $UIA::ControlTypeProperty ([System.Windows.Automation.ControlType]::ListItem))
        Check 'Режим «Отдельные папки» выбирается в настройках' (Use-Element (WaitFor { Search $condition } 5))
        Check 'Выбор режима записан' ([bool](WaitFor { (St-Json).folders.mode -eq 'separate' } 5)); Stop-App
        # Выбор самой папки — системный диалог; адреса задаются в settings.json.
        St-Folders @{ videos = $videos; shots = $shots }; St-Again; Pick-Scene; Check 'Ролик в папке видео' ([bool](St-Record $videos))
        Check 'Снимок в папке снимков' ([bool](St-Take $shots)); Check 'Прежние файлы не перенесены' ((St-Listing) -eq $old) "$old"; Stop-App; St-Again
        St-Settings 'SettingsNavStorage'; $v = (ById 'SettingsFolderVideoPath').Current.Name; $s = (ById 'SettingsFolderShotPath').Current.Name
        Check 'Перезапуск сохраняет выбор' ($v -eq $videos -and $s -eq $shots) "$v | $s"; Shot 'A20-раздельные'; Press-Id 'SettingsFolderVideoRestore'
        Check '«Вернуть стандартную» в настройках' ([bool](WaitFor { -not (St-Json).folders.videos } 5)); St-Close '*Настройки*'; Stop-App

        if (-not $letter) { throw 'Нет свободной буквы диска' }; & subst.exe "${letter}:" $disk; St-Folders @{ shots = "${letter}:\снимки" }; St-Again
        & subst.exe "${letter}:" /d; $count = @(Get-ChildItem $base, $standard -Recurse -Filter *.png -ErrorAction SilentlyContinue).Count; St-Monitor-Shot
        Check 'О недоступном диске есть сообщение' ((Card-Title 'folder-shot' 10) -like '*Снимок не сохранён'); $text = ById 'CardText-folder-shot' 2
        Check 'В сообщении назван путь' ([bool]($text -and $text.Current.Name -like "*${letter}:\*"))
        $now = @(Get-ChildItem $base, $standard -Recurse -Filter *.png -ErrorAction SilentlyContinue).Count
        Check 'Молча в другое место не сохранено' ($now -eq $count) "было $count, стало $now"; Shot 'A20-диск'; & subst.exe "${letter}:" $disk
        Press-Id 'CardAction-folder-shot-0'; Check '«Повторить» сохраняет тот же снимок' ([bool](St-New "$disk\снимки" '*.png' @()))
        & subst.exe "${letter}:" /d; $known = St-Known $standard '*.png'; St-Monitor-Shot; [void](ById 'CardAction-folder-shot-1' 10)
        Press-Id 'CardAction-folder-shot-1'; $file = St-New $standard '*.png' $known
        Check '«Вернуть стандартную» по команде сохраняет снимок' ([bool]$file) "$($file.FullName)"
        Check 'Настройка вернулась к стандартной' ([bool](WaitFor { -not (St-Json).folders.shots } 5)); Stop-App
    } finally {
        if ($letter -and (Test-Path "${letter}:\")) { & subst.exe "${letter}:" /d }; Remove-Item $base -Recurse -Force -ErrorAction SilentlyContinue
    }
}

Section 'Отсчёт: начать сразу, отменить, заново' {
    St-Start 'count' @{ video = @{ countdown = 5 } }; Pick-Scene; Press-Id 'Record'
    Check 'Идёт отсчёт' ([bool](ById 'CountdownCancel' 8) -and -not (ById 'Stop' 0.2)); Shot 'Отсчёт'; Press-Id 'CountdownCancel'
    Check 'Отмена возвращает готовность' ([bool](ById 'Record' 5)); Start-Sleep -Milliseconds 5500
    Check 'После отмены запись не началась' ((-not (ById 'Stop' 0.2)) -and (Videos).Count -eq 0); Press-Id 'Record'; [void](ById 'CountdownSkip' 8)
    $clock = [Diagnostics.Stopwatch]::StartNew(); Press-Id 'CountdownSkip'; $ok = ById 'Stop' 8
    Check '«Начать сразу» не ждёт конца отсчёта' ($ok -and $clock.Elapsed.TotalSeconds -lt 3) ('{0:n1} с' -f $clock.Elapsed.TotalSeconds); Start-Sleep 1
    Check 'Запись после пропуска сохраняется' ([bool](St-Stop $script:Files)); Press-Id 'Record'; [void](ById 'CountdownRestart' 8); Start-Sleep -Milliseconds 2500
    $clock.Restart(); Press-Id 'CountdownRestart'; $ok = ById 'Stop' 12
    Check '«Начать заново» считает сначала' ($ok -and $clock.Elapsed.TotalSeconds -gt 4.2) ('{0:n1} с' -f $clock.Elapsed.TotalSeconds); Start-Sleep 1
    [void](St-Stop $script:Files); Stop-App
}

Section 'Компактный режим' {
    St-Start 'compact'; $full = @(St-Root 'Record')[0].Current.BoundingRectangle.Width; Press-Id 'More'; Press-Id 'MoreCompact'; $expand = ById 'Expand' 5
    Start-Sleep -Milliseconds 600  # ширина меняется плавно
    $narrow = @(St-Root 'Record')[0].Current.BoundingRectangle.Width
    Check 'Панель стала компактной' ($expand -and $narrow -lt $full -and -not (ById 'Microphone' 0.2)) "ширина $full -> $narrow"
    Check 'В компактной есть запись и снимок' ((ById 'Record' 2) -and (ById 'Camera' 2)); Shot 'Компактный'; Press-Id 'Expand'
    Check 'Панель развёрнута обратно' ([bool](ById 'Microphone' 5)); Start-Sleep -Milliseconds 600; $again = @(St-Root 'Record')[0].Current.BoundingRectangle.Width
    Check 'Ширина восстановилась' ([Math]::Abs($again - $full) -le 2) "$full -> $again"; Stop-App
}

Section 'История и копирование файла' {
    St-Start 'history'; Pick-Scene; [System.Windows.Forms.Clipboard]::Clear(); $video = St-Record $script:Files
    if (-not $video) { throw 'Нет ролика для истории' }; Press-Id 'CardAction-saved-1'; $path = $video.FullName
    # Папка временных файлов на CI записана коротким именем: сравнивается сам файл, а не строка пути.
    $copied = { foreach ($f in [System.Windows.Forms.Clipboard]::GetFileDropList()) { if ((Test-Path $f) -and (Get-Item $f).FullName -eq (Get-Item $path).FullName) { return $true } } }
    $held = { "в буфере: $(@([System.Windows.Forms.Clipboard]::GetFileDropList()) -join ', '); ждали: $path" }
    Check '«Скопировать файл» на карточке кладёт файл в буфер' ([bool](WaitFor $copied 5)) (& $held); [System.Windows.Forms.Clipboard]::Clear()
    Press-Id 'More'; Press-Id 'MoreHistory'; $copy = WaitFor { Search-Like 'HistoryCopy' "*$($video.Name)*" } 8; Check 'Ролик есть в истории' ([bool]$copy)
    [void](Use-Element $copy); Check 'Копирование из истории кладёт файл в буфер' ([bool](WaitFor $copied 5)) (& $held)
    [void](Use-Element (Search-Like 'HistoryMore' "*$($video.Name)*")); Start-Sleep -Milliseconds 400; Press-Id 'HistoryRename'
    (ById 'HistoryRenameInput').GetCurrentPattern([System.Windows.Automation.ValuePattern]::Pattern).SetValue('renamed-clip'); Press-Id 'HistoryRenameSave'
    $renamed = Join-Path $script:Files 'renamed-clip.mp4'
    Check 'Переименование меняет имя файла' ([bool](WaitFor { (Test-Path $renamed) -and -not (Test-Path $path) } 5))
    $row = WaitFor { Search-Like 'HistoryMore' '*renamed-clip.mp4*' } 5; Check 'Запись списка получила новое имя' ([bool]$row); Shot 'История'
    $store = "$($script:Data)\history.json"
    Check 'history.json знает новое имя' ([bool](WaitFor { (Test-Path $store) -and (Select-String $store -Pattern 'renamed-clip' -Quiet) } 5))
    [void](Use-Element $row); Start-Sleep -Milliseconds 400; Press-Id 'HistoryRemove'
    Check '«Убрать из списка» убирает запись' ([bool](WaitFor { -not (Search-Like 'HistoryMore' '*renamed-clip.mp4*') } 5))
    Check 'Файл после удаления из списка остался' (Test-Path $renamed)
    Check 'history.json без убранной записи' ([bool](WaitFor { (Test-Path $store) -and -not (Select-String $store -Pattern 'renamed-clip' -Quiet) } 5))
    St-Close '*Последние файлы*'; Stop-App
}

Section 'Редактор снимка' {
    St-Start 'editor'; Pick-Scene; Press-Id 'CameraModes'; Press-Id 'ShotCurrent'; $original = St-New $script:Files '*.png' @()
    if (-not $original) { throw 'Исходный снимок не сохранён' }; $hash = (Get-FileHash $original.FullName).Hash; Press-Id 'CardAction-shot-1'
    if (-not (ById 'ShotCanvas' 10)) { throw 'Редактор не открылся' }; $source = New-Object System.Drawing.Bitmap $original.FullName
    # Клиентские координаты сцены 1200x640 в точки снимка.
    $bx = [int](($source.Width - 1200) / 2); $by = $source.Height - 640 - $bx
    function St-Edit([string]$tool, $x1, $y1, $x2, $y2) {
        Press-Id $tool; $c = (ById 'ShotCanvas').Current.BoundingRectangle
        $k = [Math]::Min(1.0, [Math]::Min(($c.Width - 24) / $source.Width, ($c.Height - 24) / $source.Height))
        $x = $c.X + ($c.Width - $source.Width * $k) / 2; $y = $c.Y + ($c.Height - $source.Height * $k) / 2
        Drag ($x + ($bx + $x1) * $k) ($y + ($by + $y1) * $k) ($x + ($bx + $x2) * $k) ($y + ($by + $y2) * $k)
    }
    St-Edit 'ShotRectangle' 400 450 700 600; St-Edit 'ShotBlur' 40 325 580 395; St-Edit 'ShotCrop' 20 20 820 620; Press-Id 'ShotCropApply'
    Start-Sleep -Milliseconds 700; Shot 'Редактор'; $reviewed = ById 'ShotReviewed' 0.5
    if ($reviewed) { [void](Use-Element $reviewed); Start-Sleep -Milliseconds 300 }; [System.Windows.Forms.Clipboard]::Clear(); Press-Id 'ShotCopy'
    $clip = WaitFor { [System.Windows.Forms.Clipboard]::GetImage() } 10; $known = @(Pictures | ForEach-Object FullName); Press-Id 'ShotSave'
    $saved = St-New $script:Files '*.png' $known; Check 'Изменённая копия сохранена новым файлом' ([bool]$saved)
    Check 'Исходный снимок не изменён' ((Get-FileHash $original.FullName).Hash -eq $hash)
    Check 'Редактор закрылся после сохранения' ([bool](WaitFor { -not (ById 'ShotCanvas' 0.2) } 5))
    if ($saved) {
        $edit = New-Object System.Drawing.Bitmap $saved.FullName
        Check 'Обрезка дала 800x600' ([Math]::Abs($edit.Width - 800) -le 6 -and [Math]::Abs($edit.Height - 600) -le 6) "$($edit.Width)x$($edit.Height)"
        $line = [SkAcceptSettings]::Like([SkAcceptSettings]::Part($edit, 370, 505, 20, 1), $stYellow, 40)
        Check 'Нарисованный прямоугольник в файле' ($line -gt 0) "жёлтых точек на кромке: $line"
        $was = [SkAcceptSettings]::Dark([SkAcceptSettings]::Part($source, $bx + 60, $by + 335, 480, 55))
        $is = [SkAcceptSettings]::Dark([SkAcceptSettings]::Part($edit, 40, 315, 480, 55))
        Check 'Размытый код не читается' ($was -gt 300 -and $is -lt $was * 0.1) "тёмных точек $was -> $is"
        $diff = [SkAcceptSettings]::Differ([SkAcceptSettings]::Part($source, $bx + 440, $by + 80, 100, 150),
            [SkAcceptSettings]::Part($edit, 420, 60, 100, 150), 4)
        Check 'Нетронутая клетка совпадает с исходной' ($diff -eq 0) "отличий: $diff"
        $ok = $clip -and $clip.Width -eq $edit.Width -and $clip.Height -eq $edit.Height; $n = 0
        if ($ok) {
            $pasted = [SkAcceptSettings]::Part($clip, 0, 0, $clip.Width, $clip.Height)
            $n = [SkAcceptSettings]::Differ($pasted, [SkAcceptSettings]::Part($edit, 0, 0, $edit.Width, $edit.Height), 4)
        }
        Check 'В буфере та же картинка, что в файле' ($ok -and $n -eq 0) "размер совпал: $([bool]$ok), отличий: $n"
        Copy-Item $saved.FullName "$($out.FullName)\редактор-итог.png"; $edit.Dispose()
    }
    $source.Dispose(); Stop-App
}

Section 'Первый запуск' {
    St-Start 'first' @{ general = @{ theme = 'light'; firstRunDone = $false } }
    Check 'Показана подсказка первого запуска' ((Card-Title 'welcome' 8) -like '*Выберите, что записать'); $text = ById 'CardText-welcome' 2
    Check 'В подсказке названы папки' ([bool]($text -and $text.Current.Name.Contains($script:Files))) "$(if ($text) { $text.Current.Name })"
    foreach ($i in 0..2) { Check "Есть действие $i подсказки" ([bool](ById "CardAction-welcome-$i" 2)) }
    Check 'Ничего не записано и не снято' ((-not (ById 'Stop' 0.2)) -and (Videos).Count -eq 0 -and (Pictures).Count -eq 0); Shot 'Первый-запуск'
    Press-Id 'CardAction-welcome-0'; Check 'Ответ запомнен' ([bool](WaitFor { (St-Json).general.firstRunDone } 5)); Stop-App; St-Again
    Check 'После перезапуска подсказки нет' (-not (ById 'CardTitle-welcome' 2)); Stop-App
}

Section 'Диагностика без путей и названий окон' {
    try {
        St-Start 'report'; Pick-Scene; Check 'Есть запись для журнала' ([bool](St-Record $script:Files)); St-Settings 'SettingsNavData'
        Press-Id 'SettingsReportShow'; $box = ById 'SettingsReportText' 8
        $report = WaitFor { $v = $box.GetCurrentPattern([System.Windows.Automation.ValuePattern]::Pattern).Current.Value; if ($v -match 'app\.start') { $v } } 8
        Check 'Отчёт содержит журнал' ([bool]$report); $secret = 'Тестовая сцена', $env:USERNAME, 'sk-ui', 'AppData', 'Users', 'Запись_', '.mp4'
        $found = @($secret | Where-Object { "$report" -like "*$_*" })
        Check 'В отчёте нет путей, имён файлов и окон' ($report -and $found.Count -eq 0) ($found -join ', ')
        $log = Get-Content "$($script:Data)\logs\events.log" -Raw -Encoding UTF8; $found = @($secret | Where-Object { "$log" -like "*$_*" })
        Check 'Их нет и в самом журнале' ($log -and $found.Count -eq 0) ($found -join ', '); [System.Windows.Forms.Clipboard]::Clear()
        Press-Id 'SettingsReportCopy'; $clip = WaitFor { [System.Windows.Forms.Clipboard]::GetText() } 5
        Check 'Отчёт копируется' (("$clip" -replace '\s') -eq ("$report" -replace '\s')); Shot 'Диагностика'; St-Close '*Настройки*'
    } finally { Stop-App }
}
