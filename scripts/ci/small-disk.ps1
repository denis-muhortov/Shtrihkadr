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
function Disk-Remove {
    [IO.File]::WriteAllLines($diskScript, [string[]]@("select vdisk file=`"$diskFile`"", 'detach vdisk'), [Text.Encoding]::ASCII)
    $text = & diskpart.exe /s $diskScript; Remove-Item $diskFile, $diskScript -Force -ErrorAction SilentlyContinue
    if (Test-Path $diskFile) { Write-Host "Том не убран: $(($text | Where-Object { $_ }) -join ' ')" }
}
