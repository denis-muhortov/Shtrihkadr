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
& "$PSScriptRoot\copy-installer-licenses.ps1" -AppDirectory $source -InnoCompiler $iscc
# Свободное место, которого потребует установщик: те же файлы, что в разделе [Files], с запасом на деинсталлятор
# и на замену файлов при обновлении; во временной папке — проверка компонентов и служебные файлы Inno Setup.
$bytes = (Get-ChildItem $source -Recurse -File | Where-Object { $_.Extension -notin '.pdb', '.lib', '.exp', '.ilk' } |
    Measure-Object Length -Sum).Sum
$requiredMB = [int][math]::Ceiling($bytes * 1.1 / 1MB) + 20
$tempMB = [int][math]::Ceiling((Get-Item $check).Length / 1MB) + 10
# ISCC дописывает файл постепенно, и открытое окно Проводника успевает запомнить для него пустой значок:
# собираем в стороне и переносим уже готовый.
$output = "$root\build\installer"
$staging = "$root\build\installer-staging"
$stem = "Shtrihkadr-Setup-$Version-x64"
$name = "$stem.exe"
$manifest = "$stem.manifest.txt"
# Предыдущие незавершённые сборки и их файлы не трогаем.
New-Item -ItemType Directory -Path $staging | Out-Null
& $iscc /Qp "/O$staging" "/DAppVersion=$Version" "/DSourceDir=$source" "/DCheckExe=$check" "/DRequiredMB=$requiredMB" "/DTempMB=$tempMB" "$root\installer\shtrihkadr.iss"
if ($LASTEXITCODE) { throw "Inno Setup завершился с кодом $LASTEXITCODE" }
New-Item -ItemType Directory -Force $output | Out-Null
# Локальная проверка поставки использует список файлов именно из этой сборки.
Move-Item -LiteralPath "$staging\$manifest" -Destination "$output\$manifest" -Force
Move-Item -LiteralPath "$staging\$name" -Destination "$output\$name" -Force
[IO.Directory]::Delete($staging, $false)
$setup = Get-Item "$output\$name"
# Пересборка пишет под прежним именем: просим Проводник перечитать значок этого файла, не трогая общий кэш.
Add-Type -Namespace Sk -Name Explorer -MemberDefinition @'
[DllImport("shell32.dll", CharSet = CharSet.Unicode)]
public static extern void SHChangeNotify(int eventId, uint flags, string item1, IntPtr item2);
'@
# SHCNE_UPDATEITEM; SHCNF_PATHW | SHCNF_FLUSH.
[Sk.Explorer]::SHChangeNotify(0x2000, 0x1005, $setup.FullName, [IntPtr]::Zero)
Write-Host ("Установщик: {0} ({1:n1} МБ), SHA-256 {2}" -f $setup.FullName, ($setup.Length / 1MB), (Get-FileHash $setup).Hash)
