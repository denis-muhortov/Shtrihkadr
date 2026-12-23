# Маленький временный том в файле: на нём можно кончиться месту, не трогая диск машины. Только для CI.
$diskFile = Join-Path $env:TEMP 'sk-disk.vhd'; $diskScript = Join-Path $env:TEMP 'sk-diskpart.txt'
function Disk-Create([int]$mb = 600) {
    $letter = 'T', 'U', 'V', 'W', 'X' | Where-Object { -not (Test-Path "${_}:\") } | Select-Object -First 1
    if (Test-Path $diskFile) { Disk-Remove }  # остался от шага, убитого по времени
    [IO.File]::WriteAllLines($diskScript, [string[]]@("create vdisk file=`"$diskFile`" maximum=$mb type=expandable", "select vdisk file=`"$diskFile`"",
            'attach vdisk', 'create partition primary', 'format fs=ntfs quick label=SKTEST', "assign letter=$letter"), [Text.Encoding]::ASCII)
    $text = & diskpart.exe /s $diskScript
    for ($i = 0; $i -lt 40 -and -not (Test-Path "${letter}:\"); $i++) { Start-Sleep -Milliseconds 500 }
    if (-not (Test-Path "${letter}:\")) { throw "Том не создан: $($text -join ' ')" }
    $letter
}
# Отключить том, как выдернутый диск, и вернуть его под прежней буквой. diskpart для этого не годится: служба
# виртуальных дисков теряет состояние тома и отвечает «уже отключён», хотя том на месте.
function Disk-Detach { try { [void](Dismount-DiskImage -ImagePath $diskFile -ErrorAction Stop) } catch { Write-Host "Том не отключён: $($_.Exception.Message)" } }
function Disk-Attach { try { [void](Mount-DiskImage -ImagePath $diskFile -ErrorAction Stop) } catch { Write-Host "Том не подключён: $($_.Exception.Message)" } }
function Disk-Remove {
    Disk-Detach; Remove-Item $diskFile, $diskScript -Force -ErrorAction SilentlyContinue
    if (Test-Path $diskFile) { Write-Host 'Файл тома не удалён' }
}
