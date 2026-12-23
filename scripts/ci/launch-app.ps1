# Запуск собранного приложения и снимок рабочего стола. Исключение окон из захвата отключено переменной,
# иначе панели на снимке не будет.
$ErrorActionPreference = 'Stop'
$env:SK_UI_SCREENSHOTS = '1'
$env:SK_DATA_DIR = Join-Path $env:TEMP 'sk-ui-data'
New-Item -ItemType Directory -Force artifacts | Out-Null
$app = Start-Process build\bin\Release\Shtrihkadr\Shtrihkadr.exe -PassThru
Start-Sleep -Seconds 6
$app.Refresh()
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
$b = [System.Windows.Forms.SystemInformation]::VirtualScreen
$bmp = New-Object System.Drawing.Bitmap $b.Width, $b.Height
[System.Drawing.Graphics]::FromImage($bmp).CopyFromScreen($b.Location, [System.Drawing.Point]::Empty, $b.Size)
$bmp.Save("$pwd\artifacts\desktop.png")
Get-ChildItem build\bin\Release\Shtrihkadr -Recurse -File |
    ForEach-Object { '{0,12} {1}' -f $_.Length, $_.FullName.Substring($pwd.Path.Length) } | Out-File artifacts\files.txt
if ($app.HasExited) {
    Get-WinEvent -FilterHashtable @{LogName = 'Application'; Id = 1000, 1026 } -MaxEvents 5 -ErrorAction SilentlyContinue |
        Format-List Message | Out-String | Write-Host
    throw "Приложение завершилось с кодом $($app.ExitCode)"
}
Stop-Process -Id $app.Id -Force
