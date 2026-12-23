# Проверка установщика на одноразовой машине CI. На компьютере разработчика не запускать:
# скрипт устанавливает и удаляет программу и меняет автозапуск текущего пользователя.
# -MediaMissing: на время проверки убирает библиотеку Media Foundation, как в Windows N, затем возвращает.
# -Next: установщик следующей версии для проверки обновления. Без него поверх ставится та же версия.
param([Parameter(Mandatory)][string]$Setup, [switch]$MediaMissing, [string]$Next = '')
$ErrorActionPreference = 'Stop'
$app = "$env:LOCALAPPDATA\Programs\Shtrihkadr"
$exe = "$app\Shtrihkadr.exe"
$data = "$env:LOCALAPPDATA\Shtrihkadr"
$run = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run'
$link = "$env:APPDATA\Microsoft\Windows\Start Menu\Programs\Штрихкадр.lnk"
$uninstallKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\{9B1F7C52-6A0E-4D1B-9C53-2F6A8D7E41C3}_is1'
$logs = New-Item -ItemType Directory -Force artifacts\installer
$failed = 0

function Check([string]$name, [bool]$ok) {
    Write-Host ('{0}  {1}' -f $(if ($ok) { 'ОК  ' } else { 'СБОЙ' }), $name)
    if (-not $ok) { $script:failed++ }
}
function RunValue { (Get-ItemProperty $run -ErrorAction SilentlyContinue).Shtrihkadr }
function Install([string]$log, [string[]]$more = @()) {
    $p = Start-Process $Setup -ArgumentList (@('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', "/LOG=$logs\$log.log") + $more) -PassThru -Wait
    return $p.ExitCode
}
function Processes { @(Get-Process Shtrihkadr -ErrorAction SilentlyContinue).Count }
function WaitFor([scriptblock]$waitProbe, [int]$waitSeconds = 15) {
    for ($waitStep = 0; $waitStep -lt $waitSeconds * 5; $waitStep++) { if (& $waitProbe) { return $true }; Start-Sleep -Milliseconds 200 }
    return $false
}

if ($MediaMissing) {
    $library = "$env:SystemRoot\System32\mfplat.dll"
    takeown /F $library | Out-Null
    icacls $library /grant "$($env:USERNAME):F" | Out-Null
    Rename-Item $library 'mfplat.dll.off'
    try { $code = Install 'media-missing' } finally { Rename-Item "$library.off" 'mfplat.dll' }
    Select-String -Path "$logs\media-missing.log" -Pattern 'media_check: \d+' | Select-Object -Last 1 | ForEach-Object { Write-Host $_.Line }
    Check "Без Media Foundation установка остановлена (код $code)" ($code -eq 7)
    Check 'Частичной установки нет' (-not (Test-Path $app) -and -not (Test-Path $uninstallKey) -and -not (Test-Path $link) -and -not (RunValue))
    exit $failed
}

# Копия, которую ставили для проверок интерфейса.
$copy = 'build\bin\Release\Shtrihkadr\unins000.exe'
if (Test-Path $copy) {
    Get-Process Shtrihkadr -ErrorAction SilentlyContinue | Stop-Process -Force
    Start-Process $copy -ArgumentList '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART' -Wait
    [void](WaitFor { -not (Test-Path $uninstallKey) })
}

. "$PSScriptRoot\small-disk.ps1"
$letter = Disk-Create 60
try {
    $code = Install 'low-disk' @("/DIR=${letter}:\Shtrihkadr")
    $reason = Select-String -Path "$logs\low-disk.log" -Pattern 'Мало места[^.]*\.[^.]*\.' | Select-Object -Last 1
    if ($reason) { Write-Host $reason.Matches[0].Value }
    Check "На маленьком диске установка остановлена заранее (код $code)" ($code -eq 7 -and $reason)
    Check 'На нём ничего не осталось' (-not (Test-Path "${letter}:\Shtrihkadr") -and -not (Test-Path $uninstallKey) -and -not (RunValue))
} finally { Disk-Remove }

$code = Install 'install'
Check "Чистая установка без администратора и сети (код $code)" ($code -eq 0)
Check 'Программа на месте' (Test-Path $exe)
Check 'Ярлык в меню «Пуск»' (Test-Path $link)
Check 'Автозапуск с ключом --login' ((RunValue) -eq "`"$exe`" --login")
Check 'Запись в списке приложений' ((Get-ItemProperty $uninstallKey).DisplayName -eq 'Штрихкадр')

Start-Process $exe -ArgumentList '--login'
Check 'Запуск, как при входе в Windows' (WaitFor { (Processes) -eq 1 -and (Test-Path "$data\settings.json") })
Start-Sleep -Seconds 3
Start-Process $exe
Start-Sleep -Seconds 2
Check 'Повторный запуск не создаёт вторую копию' ((Processes) -eq 1)
$settings = Get-Content "$data\settings.json" -Raw | ConvertFrom-Json
Check 'Флажок «поверх окон» применён' ($settings.general.alwaysOnTop -eq $true)

# Данные пользователя, которые обязаны пережить обновление и удаление.
$settings.general.theme = 'dark'
$videos = New-Item -ItemType Directory -Force "$([Environment]::GetFolderPath('MyVideos'))\Штрихкадр"
$shots = New-Item -ItemType Directory -Force "$([Environment]::GetFolderPath('MyPictures'))\Штрихкадр"
$fragment = New-Item -ItemType Directory -Force "$data\sessions\test"
foreach ($folder in $videos, $shots, $fragment) { Set-Content "$folder\keep.txt" 'не удалять' }

$mutex = New-Object System.Threading.Mutex $true, 'Local\Shtrihkadr.Recording'
$before = (Get-Item $exe).LastWriteTimeUtc
$code = Install 'recording'
Check "Во время записи обновление отложено (код $code)" ($code -eq 7)
Check 'Программа продолжает работать' ((Processes) -eq 1 -and (Get-Item $exe).LastWriteTimeUtc -eq $before)
$mutex.ReleaseMutex(); $mutex.Dispose()

& $exe --quit
Check 'Команда --quit закрывает программу' (WaitFor { (Processes) -eq 0 })
$settings | ConvertTo-Json -Depth 8 | Set-Content "$data\settings.json" -Encoding utf8
Remove-ItemProperty $run -Name Shtrihkadr
Start-Process $exe
[void](WaitFor { (Processes) -eq 1 }); Start-Sleep -Seconds 3
function SettingsText { Get-Content "$data\settings.json" -Raw -Encoding UTF8 | ConvertFrom-Json | ConvertTo-Json -Depth 8 -Compress }
$kept = SettingsText
$was = [version](Get-ItemProperty $uninstallKey).DisplayVersion
$kind = 'Переустановка той же версии'
if ($Next) { $Setup = $Next; $kind = 'Обновление' }
else { Write-Host 'НЕ ПРОВЕРЕНО  Обновление на следующую версию  (нет её установщика)' }
$code = Install 'upgrade'
Check "$kind поверх работающей программы (код $code)" ($code -eq 0)
Check 'Настройки сохранены' ((Get-Content "$data\settings.json" -Raw | ConvertFrom-Json).general.theme -eq 'dark')
Check 'Все настройки без изменений' ((SettingsText) -eq $kept)
if ($Next) { Check 'Установлена более новая версия' ([version](Get-ItemProperty $uninstallKey).DisplayVersion -gt $was) }
Check 'Отключённый автозапуск не вернулся' (-not (RunValue))

New-ItemProperty $run -Name Shtrihkadr -Value "`"$exe`" --login" -Force | Out-Null
Start-Process $exe
[void](WaitFor { (Processes) -eq 1 }); Start-Sleep -Seconds 3
$p = Start-Process "$app\unins000.exe" -ArgumentList '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', "/LOG=$logs\uninstall.log" -PassThru -Wait
[void](WaitFor { -not (Test-Path $exe) })
Check "Удаление (код $($p.ExitCode))" ($p.ExitCode -eq 0 -and (Processes) -eq 0)
Check 'Файлы программы удалены' (-not (Test-Path $app))
Check 'Автозапуск и ярлык удалены' (-not (RunValue) -and -not (Test-Path $link) -and -not (Test-Path $uninstallKey))
Check 'Ролики, снимки, фрагменты и настройки остались' ((Test-Path "$videos\keep.txt") -and (Test-Path "$shots\keep.txt") -and (Test-Path "$fragment\keep.txt") -and (Test-Path "$data\settings.json"))

Write-Host "Проверок со сбоем: $failed"
exit $failed
