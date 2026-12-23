# Искусственный источник для проверки интерфейса: цветные клетки, идущий счётчик и тестовый код для маски.
# Щелчки по кнопке считает заголовок, поэтому видно, дошло ли нажатие до программы.
param([string]$Title = 'Тестовая сцена', [int]$X = 240, [int]$Y = 160, [switch]$Flash)
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
# Без этого Windows растянула бы окно при масштабе больше 100 %: клетки должны остаться в физических пикселях.
Add-Type -Namespace Sk -Name Dpi -MemberDefinition @'
[System.Runtime.InteropServices.DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(System.IntPtr c);
[System.Runtime.InteropServices.DllImport("user32.dll")] public static extern System.IntPtr SetThreadDpiAwarenessContext(System.IntPtr c);
'@
[void][Sk.Dpi]::SetProcessDpiAwarenessContext([IntPtr](-4)); [void][Sk.Dpi]::SetThreadDpiAwarenessContext([IntPtr](-4))
$form = New-Object System.Windows.Forms.Form
$form.Text = $Title
$form.StartPosition = 'Manual'
$form.Location = New-Object System.Drawing.Point $X, $Y
$form.ClientSize = New-Object System.Drawing.Size 1200, 640
$form.BackColor = 'White'
$colors = 'SteelBlue', 'DarkSeaGreen', 'Khaki', 'LightCoral', 'MediumPurple', 'SandyBrown'
for ($i = 0; $i -lt 6; $i++) {
    $cell = New-Object System.Windows.Forms.Panel
    $cell.BackColor = $colors[$i]
    $cell.SetBounds(40 + 190 * $i, 40, 170, 240)
    $form.Controls.Add($cell)
}
$code = New-Object System.Windows.Forms.Label
$code.Text = 'КОД 4815162342'
$code.Font = New-Object System.Drawing.Font 'Segoe UI', 32
$code.SetBounds(40, 320, 560, 80)
$counter = New-Object System.Windows.Forms.Label
$counter.Font = New-Object System.Drawing.Font 'Segoe UI', 32
$counter.SetBounds(640, 320, 400, 80)
$button = New-Object System.Windows.Forms.Button
$button.Text = 'Кнопка сцены'
$button.SetBounds(40, 440, 260, 70)
$script:clicks = 0
$button.Add_Click({ $script:clicks++; $form.Text = "$Title $($script:clicks)" })
$form.Controls.AddRange(@($code, $counter, $button))
$timer = New-Object System.Windows.Forms.Timer
$timer.Interval = 50
$script:frame = 0
$timer.Add_Tick({ $script:frame++; $counter.Text = "Кадр $($script:frame)" })
$timer.Start()
if ($Flash) {
    # Долгая запись: движущаяся полоса, а раз в 5 с белая вспышка и тон 1000 Гц длиной 200 мс одним тиком.
    # Фаза считается по часам: тики таймера могут приходить реже 50 мс.
    $mover = New-Object System.Windows.Forms.Panel; $mover.BackColor = 'Black'; $mover.SetBounds(320, 540, 40, 80)
    $lamp = New-Object System.Windows.Forms.Panel; $lamp.BackColor = 'Black'; $lamp.SetBounds(1000, 440, 160, 160)
    $form.Controls.AddRange(@($mover, $lamp))
    $stream = New-Object System.IO.MemoryStream; $w = New-Object System.IO.BinaryWriter $stream; $rate = 48000; $count = 9600
    $w.Write([Text.Encoding]::ASCII.GetBytes('RIFF')); $w.Write([int](36 + $count * 2)); $w.Write([Text.Encoding]::ASCII.GetBytes('WAVEfmt '))
    $w.Write([int]16); $w.Write([int16]1); $w.Write([int16]1); $w.Write([int]$rate); $w.Write([int]($rate * 2)); $w.Write([int16]2); $w.Write([int16]16)
    $w.Write([Text.Encoding]::ASCII.GetBytes('data')); $w.Write([int]($count * 2))
    for ($i = 0; $i -lt $count; $i++) { $w.Write([int16](12000 * [Math]::Sin(2 * [Math]::PI * 1000 * $i / $rate))) }
    $w.Flush(); $stream.Position = 0
    $beep = New-Object System.Media.SoundPlayer $stream; $beep.Load()
    $watch = [Diagnostics.Stopwatch]::StartNew(); $script:lit = $false
    $timer.Add_Tick({
        $mover.Left = 320 + ($script:frame * 23) % 600
        $on = $watch.ElapsedMilliseconds % 5000 -lt 200
        if ($on -ne $script:lit) {
            $script:lit = $on; $lamp.BackColor = $(if ($on) { 'White' } else { 'Black' }); $lamp.Update()
            if ($on) { $beep.Play() }
        }
    })
}
# Без мыши счётчик показа курсора у потока начинается с -1, и над окном курсора нет.
if (-not [System.Windows.Forms.SystemInformation]::MousePresent) { [System.Windows.Forms.Cursor]::Show() }
[void]$form.ShowDialog()
