# Искусственный источник для проверки интерфейса: цветные клетки, идущий счётчик и тестовый код для маски.
# Щелчки по кнопке считает заголовок, поэтому видно, дошло ли нажатие до программы.
param([string]$Title = 'Тестовая сцена', [int]$X = 240, [int]$Y = 160)
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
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
# Без мыши счётчик показа курсора у потока начинается с -1, и над окном курсора нет.
if (-not [System.Windows.Forms.SystemInformation]::MousePresent) { [System.Windows.Forms.Cursor]::Show() }
[void]$form.ShowDialog()
