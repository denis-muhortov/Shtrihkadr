# Интеграционные тесты движка: каждый тест в своём процессе, поэтому сбой или зависание одного
# не скрывает остальные. Пример: scripts\run-engine-tests.ps1 -Filter recorder
param(
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Release',
    [string]$Filter = '',
    [int]$TimeoutSeconds = 90,
    [string]$Report = 'artifacts\engine-tests.txt'
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $root "build\bin\$Configuration\engine_tests\engine_tests.exe"
if (-not (Test-Path $exe)) { throw "Сначала соберите engine_tests: $exe" }
$utf8 = New-Object System.Text.UTF8Encoding $false
[Console]::OutputEncoding = $utf8

$names = & $exe --list | Where-Object { $_ -and (-not $Filter -or $_ -like "*$Filter*") }
if (-not $names) { throw "Нет тестов по фильтру «$Filter»" }
$passed = 0; $skipped = 0; $failed = @(); $lines = @()
foreach ($name in $names) {
    $info = New-Object System.Diagnostics.ProcessStartInfo $exe, "--exact $name"
    $info.UseShellExecute = $false
    $info.RedirectStandardOutput = $true
    $info.RedirectStandardError = $true
    $info.StandardOutputEncoding = $utf8
    $info.StandardErrorEncoding = $utf8
    $clock = [System.Diagnostics.Stopwatch]::StartNew()
    $process = [System.Diagnostics.Process]::Start($info)
    $out = $process.StandardOutput.ReadToEndAsync()
    $err = $process.StandardError.ReadToEndAsync()
    $finished = $process.WaitForExit($TimeoutSeconds * 1000)
    if (-not $finished) { $process.Kill(); $process.WaitForExit() }
    $text = ($out.Result + $err.Result).Trim()
    $code = if ($finished) { $process.ExitCode } else { 'таймаут' }
    if ($code -eq 0) {
        $status = if ($text -match 'ПРОПУСК') { $skipped++; 'ПРОПУСК' } else { $passed++; 'ОК' }
    } else {
        $status = 'СБОЙ'; $failed += $name
    }
    $line = '{0,-8} {1,6:n1} с  {2}' -f $status, $clock.Elapsed.TotalSeconds, $name
    if ($status -eq 'СБОЙ') { $line += "  (код $(if ($code -is [int]) { '0x{0:X}' -f $code } else { $code }))" }
    Write-Host $line
    if ($status -ne 'ОК') { Write-Host ($text -replace '(?m)^', '    ') }
    $lines += $line
    if ($text) { $lines += ($text -replace '(?m)^', '    ') }
}
$summary = "Тестов движка: $($names.Count), прошло: $passed, пропущено: $skipped, со сбоем: $($failed.Count)"
Write-Host $summary
$path = Join-Path $root $Report
New-Item -ItemType Directory -Force (Split-Path -Parent $path) | Out-Null
[System.IO.File]::WriteAllLines($path, [string[]]($lines + $summary), $utf8)
if ($failed.Count) { exit 1 }
