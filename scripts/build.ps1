# Сборка Штрихкадра. Пример: scripts\build.ps1 -Configuration Release
# Нужны Visual Studio 2022/2026 или Build Tools: C++, Windows SDK 10.0.26100, «Разработка приложений WinUI».
param(
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Release',
    [string[]]$Target = @(),
    [string]$Version = ''
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot

function Find-MSBuild {
    $command = Get-Command msbuild.exe -ErrorAction SilentlyContinue
    if ($command) { return $command.Source }
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path $vswhere)) { throw 'Не найдена Visual Studio. Установите Visual Studio или Build Tools с компонентами C++.' }
    $path = & $vswhere -latest -products * -requires Microsoft.Component.MSBuild -find 'MSBuild\**\Bin\amd64\MSBuild.exe' | Select-Object -First 1
    if (-not $path) { throw 'MSBuild не найден: добавьте в Visual Studio рабочую нагрузку C++.' }
    return $path
}

$msbuild = Find-MSBuild
$solution = Join-Path $root 'Shtrihkadr.sln'
$common = @($solution, '-nologo', '-m', '-v:minimal', "-p:Configuration=$Configuration", '-p:Platform=x64')
if ($Version) { $common += "-p:SkVersion=$Version" }

& $msbuild @common '-t:Restore'
if ($LASTEXITCODE) { throw "Не удалось восстановить пакеты (код $LASTEXITCODE)." }
$logs = Join-Path $root 'build\logs'
New-Item -ItemType Directory -Force -Path $logs | Out-Null
if ($Target.Count) { $common += "-t:$($Target -join ';')" }
& $msbuild @common "-bl:$logs\build-$Configuration.binlog"
if ($LASTEXITCODE) { throw "Сборка завершилась с ошибкой (код $LASTEXITCODE)." }
Write-Host "Готово: build\bin\$Configuration"
