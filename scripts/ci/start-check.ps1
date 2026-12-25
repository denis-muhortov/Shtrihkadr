# Первый запуск программы на одноразовой машине CI: панель появляется, --quit закрывает.
# -Setup: сначала поставить её установщиком туда, где её ждут проверки интерфейса.
# При сбое собирает код выхода, журнал, события Windows и стек аварийного дампа в artifacts\ui.
param([string]$Setup = '')
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\ui-lib.ps1"
if ($Setup) {
    $log = "$(New-Item -ItemType Directory -Force artifacts\installer)\for-ui.log"
    # Без ярлыка и автозапуска: кавычки доходят до установщика как есть и дают пустой список задач.
    $p = Start-Process $Setup -PassThru -Wait -ArgumentList '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', '/TASKS=""',
        "/DIR=$pwd\build\bin\Release\Shtrihkadr", "/LOG=$log"
    Check 'Установщик ставит программу' ($p.ExitCode -eq 0) "код $($p.ExitCode)"
    if ($p.ExitCode) { Get-Content $log -Encoding UTF8 -Tail 20 | Write-Host; exit 1 }
}
$dumps = New-Item -ItemType Directory -Force artifacts\ui\дампы
$key = New-Item -Force 'HKLM:\SOFTWARE\Microsoft\Windows\Windows Error Reporting\LocalDumps\Shtrihkadr.exe'
[void](New-ItemProperty $key.PSPath -Name DumpFolder -Value $dumps.FullName -Force)
[void](New-ItemProperty $key.PSPath -Name DumpType -Value 1 -PropertyType DWord -Force)

$begin = Get-Date
Start-App 'light' $true
$panel = WaitFor { $script:App.HasExited -or (ById 'Record' 0.2) } 20
Check 'Программа запускается' (-not $script:App.HasExited) $(if ($script:App.HasExited) { 'код 0x{0:X8}' -f $script:App.ExitCode })
Check 'Панель появилась' ([bool]$panel -and -not $script:App.HasExited)
Shot '00-запуск'
if (-not $script:App.HasExited) {
    Tree '00-запуск'
    Write-Host "Окна: $([Native]::Affinity($script:App.Id) -join ', ')"
    Stop-App
    Check 'Команда --quit закрывает программу' ($script:App.ExitCode -eq 0) "код $($script:App.ExitCode)"
}
if ($script:Failed) {
    Start-Sleep -Seconds 5
    foreach ($file in 'events.log', 'errors.txt') {
        $path = "$($script:Data)\logs\$file"
        if (Test-Path $path) { Write-Host "--- $file"; Get-Content $path -Encoding UTF8 | Write-Host }
    }
    Get-WinEvent -FilterHashtable @{ LogName = 'Application'; StartTime = $begin } -ErrorAction SilentlyContinue |
        Where-Object { $_.ProviderName -in 'Application Error', 'Windows Error Reporting', 'SideBySide' } |
        ForEach-Object { Write-Host "--- $($_.ProviderName)"; Write-Host $_.Message }
    $cdb = "${env:ProgramFiles(x86)}\Windows Kits\10\Debuggers\x64\cdb.exe"
    Write-Host "--- дампы: $((Get-ChildItem $dumps).Name -join ', '), отладчик: $(Test-Path $cdb)"
    $dump = Get-ChildItem $dumps -Filter *.dmp | Select-Object -First 1
    if ($dump -and (Test-Path $cdb)) {
        $local = (Get-ChildItem build\symbols -Recurse -Filter *.pdb -ErrorAction SilentlyContinue).DirectoryName -join ';'
        $symbols = "$local;srv*$env:TEMP\symbols*https://msdl.microsoft.com/download/symbols"
        & $cdb -z $dump.FullName -y $symbols -lines -c '.ecxr; kv 60; !analyze -v; q' 2>&1 | Out-File "$out\стек.txt" -Encoding utf8
        Get-Content "$out\стек.txt" -Encoding UTF8 | Select-Object -First 200 | Write-Host
    }
}
exit $script:Failed
