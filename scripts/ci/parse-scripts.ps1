# Синтаксис всех сценариев в Windows PowerShell 5.1: опечатка видна сразу, а не после установки программы.
$ErrorActionPreference = 'Stop'
$bad = 0
foreach ($file in Get-ChildItem scripts -Filter *.ps1 -Recurse) {
    $tokens = $null; $errors = $null
    [void][System.Management.Automation.Language.Parser]::ParseFile($file.FullName, [ref]$tokens, [ref]$errors)
    foreach ($e in $errors) { $bad++; Write-Host "ОШИБКА $($file.Name):$($e.Extent.StartLineNumber) $($e.Message)" }
}
Write-Host "Сценарии разобраны, ошибок: $bad"
exit [Math]::Min($bad, 1)
