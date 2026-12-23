# Ответ media_check на этой машине: запись в память и в файл. -Required: компоненты обязаны работать.
param([switch]$Required)
$check = (Get-ChildItem build\bin\Release\media_check\media_check.exe).FullName
$log = "$env:TEMP\media_check.txt"
$codes = foreach ($target in '', "$env:TEMP\media_check.mp4") {
    $p = Start-Process $check -ArgumentList (@($log, $target) | Where-Object { $_ }) -PassThru -Wait
    Write-Host "$(if ($target) { 'Файл' } else { 'Память' }): $([IO.File]::ReadAllText($log).Trim())"
    $p.ExitCode
}
if ($Required -and ($codes | Where-Object { $_ })) { exit 1 }
exit 0
