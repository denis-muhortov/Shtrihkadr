# Сборка приложения и автономного установщика. Нужен Inno Setup 6.7 или новее.
# Пример: scripts\build-installer.ps1 -Version 1.0.0
param(
    [string]$Version = '',
    [switch]$SkipBuild
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
if (-not $Version) {
    $Version = [regex]::Match([IO.File]::ReadAllText("$root\msbuild\Versions.props"), '<SkVersion[^>]*>([\d.]+)<').Groups[1].Value
}
if (-not $SkipBuild) {
    & "$PSScriptRoot\build.ps1" -Configuration Release -Target Shtrihkadr, media_check -Version $Version
}
$source = "$root\build\bin\Release\Shtrihkadr"
$check = "$root\build\bin\Release\media_check\media_check.exe"
foreach ($file in "$source\Shtrihkadr.exe", $check) { if (-not (Test-Path $file)) { throw "Нет файла $file" } }
# С признаком AppContainer обычная программа не запускается, а сборка об этом не предупреждает.
$image = [IO.File]::ReadAllBytes("$source\Shtrihkadr.exe")
if ([BitConverter]::ToUInt16($image, [BitConverter]::ToInt32($image, 0x3C) + 0x5E) -band 0x1000) {
    throw 'Shtrihkadr.exe собран для AppContainer: проверьте <AppContainer> в Shtrihkadr.vcxproj.'
}

$iscc = (Get-Command iscc.exe -ErrorAction SilentlyContinue).Source
if (-not $iscc) {
    $iscc = "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe", "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe" |
        Where-Object { Test-Path $_ } | Select-Object -First 1
}
if (-not $iscc) { throw 'Не найден Inno Setup 6. Установите его с https://jrsoftware.org/isdl.php' }
& $iscc /Qp "/DAppVersion=$Version" "/DSourceDir=$source" "/DCheckExe=$check" "$root\installer\shtrihkadr.iss"
if ($LASTEXITCODE) { throw "Inno Setup завершился с кодом $LASTEXITCODE" }
$setup = Get-Item "$root\build\installer\Shtrihkadr-Setup-$Version-x64.exe"
Write-Host ("Установщик: {0} ({1:n1} МБ), SHA-256 {2}" -f $setup.FullName, ($setup.Length / 1MB), (Get-FileHash $setup).Hash)
