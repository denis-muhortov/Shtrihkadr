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
$approved = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Explorer\StartupApproved\Run'
$appKey = 'HKCU:\Software\Shtrihkadr'
$link = "$env:APPDATA\Microsoft\Windows\Start Menu\Programs\Штрихкадр.lnk"
$desktop = "$([Environment]::GetFolderPath('Desktop'))\Штрихкадр.lnk"
$uninstallKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\{9B1F7C52-6A0E-4D1B-9C53-2F6A8D7E41C3}_is1'
$logs = New-Item -ItemType Directory -Force artifacts\installer
$failed = 0

function Check([string]$name, [bool]$ok) {
    Write-Host ('{0}  {1}' -f $(if ($ok) { 'ОК  ' } else { 'СБОЙ' }), $name)
    if (-not $ok) { $script:failed++ }
}
function RunValue { (Get-ItemProperty $run -ErrorAction SilentlyContinue).Shtrihkadr }
function ApprovedValue { (Get-ItemProperty $approved -ErrorAction SilentlyContinue).Shtrihkadr }
function SetApproved([byte]$state) {
    if (-not (Test-Path $approved)) { [void](New-Item $approved -Force) }
    $value = [byte[]](@($state) + @(0) * 11)
    [void](New-ItemProperty $approved -Name Shtrihkadr -PropertyType Binary -Value $value -Force)
}
function Install([string]$log, [string[]]$more = @()) {
    $p = Start-Process $Setup -ArgumentList (@('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', "/LOG=$logs\$log.log") + $more) -PassThru -Wait
    return $p.ExitCode
}
function Processes { @(Get-Process Shtrihkadr -ErrorAction SilentlyContinue).Count }
function WaitFor([scriptblock]$waitProbe, [int]$waitSeconds = 15) {
    for ($waitStep = 0; $waitStep -lt $waitSeconds * 5; $waitStep++) { if (& $waitProbe) { return $true }; Start-Sleep -Milliseconds 200 }
    return $false
}

# Размеры значка MAINICON, который показывает Проводник. Файл открывается только для чтения ресурсов.
function IconSizes([string]$file) {
    Add-Type -Namespace Sk -Name Resources -MemberDefinition @'
[DllImport("kernel32.dll", CharSet = CharSet.Unicode)] public static extern IntPtr LoadLibraryEx(string file, IntPtr reserved, uint flags);
[DllImport("kernel32.dll", CharSet = CharSet.Unicode)] public static extern IntPtr FindResource(IntPtr module, string name, IntPtr type);
[DllImport("kernel32.dll", CharSet = CharSet.Unicode, EntryPoint = "FindResourceW")]
public static extern IntPtr FindResourceById(IntPtr module, IntPtr name, IntPtr type);
[DllImport("kernel32.dll")] public static extern IntPtr LoadResource(IntPtr module, IntPtr info);
[DllImport("kernel32.dll")] public static extern IntPtr LockResource(IntPtr data);
[DllImport("kernel32.dll")] public static extern uint SizeofResource(IntPtr module, IntPtr info);
[DllImport("kernel32.dll")] public static extern bool FreeLibrary(IntPtr module);
'@
    $module = [Sk.Resources]::LoadLibraryEx($file, [IntPtr]::Zero, 2)  # LOAD_LIBRARY_AS_DATAFILE
    if ($module -eq [IntPtr]::Zero) { return }
    try {
        $info = [Sk.Resources]::FindResource($module, 'MAINICON', [IntPtr]14)  # RT_GROUP_ICON
        if ($info -eq [IntPtr]::Zero) { return }
        $group = New-Object byte[] ([int][Sk.Resources]::SizeofResource($module, $info))
        $data = [Sk.Resources]::LockResource([Sk.Resources]::LoadResource($module, $info))
        [Runtime.InteropServices.Marshal]::Copy($data, $group, 0, $group.Length)
        for ($i = 0; $i -lt [BitConverter]::ToUInt16($group, 4); $i++) {
            $at = 6 + 14 * $i
            $id = [IntPtr][int][BitConverter]::ToUInt16($group, $at + 12)
            $icon = [Sk.Resources]::FindResourceById($module, $id, [IntPtr]3)  # RT_ICON
            if ($icon -eq [IntPtr]::Zero -or [Sk.Resources]::SizeofResource($module, $icon) -le 40) { continue }
            if ($group[$at]) { [int]$group[$at] } else { 256 }
        }
    } finally { [void][Sk.Resources]::FreeLibrary($module) }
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

$sizes = @(IconSizes (Resolve-Path $Setup).Path)
$absent = @(16, 32, 48, 256 | Where-Object { $sizes -notcontains $_ })
Check "Значок установщика: 16, 32, 48 и 256 (есть: $($sizes -join ', '))" ($absent.Count -eq 0)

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
$missing = @('LICENSE', 'THIRD_PARTY_NOTICES.md', 'InnoSetup\license.txt', 'microsoft.windowsappsdk.winui\*\NOTICE.txt' |
    Where-Object { -not (Test-Path "$app\licenses\$_") })
Check "Лицензии рядом с программой (нет файлов: $($missing.Count))" ($missing.Count -eq 0)
Check 'Ярлык в меню «Пуск»' (Test-Path $link)
Check 'Ярлык на рабочем столе' (Test-Path $desktop)
Check 'Автозапуск с ключом --login' ((RunValue) -eq "`"$exe`" --login")
Check 'Запись в списке приложений' ((Get-ItemProperty $uninstallKey).DisplayName -eq 'Штрихкадр')
Check 'Программа не спросит об автозапуске повторно' ((Get-ItemProperty $appKey).AutostartAsked -eq 1)

Start-Process $exe -ArgumentList '--login'
Check 'Запуск, как при входе в Windows' (WaitFor { (Processes) -eq 1 -and (Test-Path "$data\settings.json") })
Start-Sleep -Seconds 3
Start-Process $exe
Start-Sleep -Seconds 2
Check 'Повторный запуск не создаёт вторую копию' ((Processes) -eq 1)
$settings = Get-Content "$data\settings.json" -Raw | ConvertFrom-Json
Check 'Панель по умолчанию поверх окон' ($settings.general.alwaysOnTop -eq $true)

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
Remove-Item $desktop -ErrorAction SilentlyContinue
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
Check 'Удалённый ярлык не вернулся' (-not (Test-Path $desktop))

# Флажки при обновлении. /MERGETASKS="" тихо применяет то, что было бы отмечено на странице мастера.
$code = Install 'keep' @('/MERGETASKS=""')
Check "Отключённые ярлык и автозапуск не отмечены (код $code)" ($code -eq 0 -and -not (RunValue) -and -not (Test-Path $desktop))
# Как после версии 1.0: ни о ярлыке, ни об автозапуске установщик ещё не спрашивал.
Remove-Item $appKey -Recurse -Force -ErrorAction SilentlyContinue
Set-ItemProperty $uninstallKey -Name DisplayVersion -Value '1.0.2'
$code = Install 'from-1.0' @('/MERGETASKS=""')
Check "После версии 1.0 отмечены ярлык и автозапуск (код $code)" ($code -eq 0 -and (RunValue) -eq "`"$exe`" --login" -and (Test-Path $desktop))
SetApproved 3  # выключено в «Автозагрузке» Windows
$code = Install 'disabled' @('/MERGETASKS="startup"')
Check "Тихая установка не снимает запрет Windows (код $code)" ($code -eq 0 -and (RunValue) -and (ApprovedValue)[0] -eq 3)
Remove-ItemProperty $approved -Name Shtrihkadr
$code = Install 'no-tasks' @('/TASKS=""')
Check "Пустой /TASKS убирает ярлык и автозапуск (код $code)" ($code -eq 0 -and -not (RunValue) -and -not (Test-Path $desktop))
$code = Install 'all-tasks' @('/TASKS="desktopicon,startup"')
Check "/TASKS возвращает ярлык и автозапуск (код $code)" ($code -eq 0 -and (RunValue) -eq "`"$exe`" --login" -and (Test-Path $desktop))

SetApproved 2  # запись есть и разрешена: удаление должно убрать и её
Start-Process $exe
[void](WaitFor { (Processes) -eq 1 }); Start-Sleep -Seconds 3
$p = Start-Process "$app\unins000.exe" -ArgumentList '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', "/LOG=$logs\uninstall.log" -PassThru -Wait
[void](WaitFor { -not (Test-Path $exe) })
Check "Удаление (код $($p.ExitCode))" ($p.ExitCode -eq 0 -and (Processes) -eq 0)
Check 'Файлы программы удалены' (-not (Test-Path $app))
Check 'Автозапуск удалён' (-not (RunValue) -and -not (ApprovedValue))
Check 'Ярлыки и записи реестра удалены' (-not (Test-Path $link) -and -not (Test-Path $desktop) -and -not (Test-Path $appKey) -and -not (Test-Path $uninstallKey))
Check 'Ролики, снимки, фрагменты и настройки остались' ((Test-Path "$videos\keep.txt") -and (Test-Path "$shots\keep.txt") -and (Test-Path "$fragment\keep.txt") -and (Test-Path "$data\settings.json"))

Write-Host "Проверок со сбоем: $failed"
exit $failed
