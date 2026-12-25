# Оригинальные лицензии поставки. Вызывается до упаковки, включая сборку с -SkipBuild.
# Без -InnoCompiler получается состав для MSIX: в нём нет ничего от Inno Setup.
param(
    [Parameter(Mandatory)][string]$AppDirectory,
    [string]$InnoCompiler = '',
    [string]$NuGetPackages = ''
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$app = Get-Item -LiteralPath $AppDirectory
$buildDirectory = [IO.Path]::GetFullPath("$root\build\bin\Release\Shtrihkadr")
$testDirectory = [IO.Path]::GetFullPath("$root\.tmp") + '\'
if (-not $app.PSIsContainer -or
    ($app.FullName -ne $buildDirectory -and -not $app.FullName.StartsWith($testDirectory, [StringComparison]::OrdinalIgnoreCase))) {
    throw 'Каталог приложения должен находиться в build/bin/Release/Shtrihkadr или .tmp текущего проекта.'
}
for ($ancestor = $app; $ancestor.FullName -ne $root; $ancestor = $ancestor.Parent) {
    if ($ancestor.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Путь приложения не должен содержать точки повторного анализа.' }
}
if (-not $NuGetPackages) {
    $NuGetPackages = $env:NUGET_PACKAGES
    if (-not $NuGetPackages) { $NuGetPackages = Join-Path $env:USERPROFILE '.nuget\packages' }
}
[xml]$versions = [IO.File]::ReadAllText("$root\msbuild\Versions.props")
$properties = $versions.Project.PropertyGroup
$winui = [string]$properties.SkWinUIVersion
$cppwinrt = [string]$properties.SkCppWinRTVersion
$webview = [string]$properties.SkWebView2Version
foreach ($version in $winui, $cppwinrt, $webview) {
    if ($version -notmatch '^\d+(\.\d+){2,3}$') { throw 'Некорректная версия зависимости в Versions.props.' }
}
$files = @(
    @{ Source = "$root\LICENSE"; Target = 'LICENSE' },
    @{ Source = "$root\THIRD_PARTY_NOTICES.md"; Target = 'THIRD_PARTY_NOTICES.md' }
)
if ($InnoCompiler) {
    if (-not (Test-Path -LiteralPath $InnoCompiler -PathType Leaf)) { throw 'Не найден компилятор Inno Setup.' }
    # Chocolatey кладёт в PATH только ссылку на ISCC.exe, поэтому смотрим и в обычных папках Inno Setup.
    $innoDirectories = @(
        (Split-Path -Parent (Get-Item -LiteralPath $InnoCompiler).FullName),
        "${env:ProgramFiles(x86)}\Inno Setup 6",
        "$env:LOCALAPPDATA\Programs\Inno Setup 6"
    )
    $innoLicense = $innoDirectories | ForEach-Object { "$_\license.txt" } |
        Where-Object { Test-Path -LiteralPath $_ -PathType Leaf } | Select-Object -First 1
    if (-not $innoLicense) { throw 'Не найдена лицензия Inno Setup: файл license.txt из его папки.' }
    $files += @{ Source = $innoLicense; Target = 'InnoSetup\license.txt' }
}
$packages = @(
    @{ Id = 'microsoft.windowsappsdk.winui'; Version = $winui; Files = @('license.txt', 'NOTICE.txt') },
    @{ Id = 'microsoft.windowsappsdk.base'; Version = $winui; Files = @('license.txt', 'NOTICE.txt') },
    @{ Id = 'microsoft.windowsappsdk.foundation'; Version = $winui; Files = @('license.txt') },
    @{ Id = 'microsoft.windowsappsdk.interactiveexperiences'; Version = $winui; Files = @('license.txt') },
    @{ Id = 'microsoft.windows.cppwinrt'; Version = $cppwinrt; Files = @('LICENSE') },
    @{ Id = 'microsoft.web.webview2'; Version = $webview; Files = @('LICENSE.txt', 'NOTICE.txt') }
)
foreach ($package in $packages) {
    $relative = "$($package.Id)\$($package.Version)"
    $directory = Join-Path $NuGetPackages $relative
    foreach ($name in $package.Files) {
        $files += @{ Source = Join-Path $directory $name; Target = "$relative\$name" }
    }
    # Эти два пакета сейчас не содержат NOTICE, но при обновлении не потеряем добавленный файл.
    if ('NOTICE.txt' -notin $package.Files -and (Test-Path -LiteralPath "$directory\NOTICE.txt" -PathType Leaf)) {
        $files += @{ Source = "$directory\NOTICE.txt"; Target = "$relative\NOTICE.txt" }
    }
}
# Проверяем и читаем весь комплект до удаления прежней версии папки.
foreach ($file in $files) {
    if (-not (Test-Path -LiteralPath $file.Source -PathType Leaf)) { throw "Нет файла лицензии $($file.Target). Восстановите зависимости или установите Inno Setup." }
    $file.Bytes = [IO.File]::ReadAllBytes($file.Source)
    if (-not $file.Bytes.Length) { throw "Пустой файл лицензии $($file.Target)." }
}
$destination = [IO.Path]::GetFullPath((Join-Path $app.FullName 'licenses'))
if ((Split-Path -Parent $destination) -ne $app.FullName.TrimEnd('\')) { throw 'Каталог лицензий должен находиться внутри каталога приложения.' }
if (Test-Path -LiteralPath $destination) {
    $old = Get-Item -LiteralPath $destination -Force
    if (-not $old.PSIsContainer -or ($old.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
        @(Get-ChildItem -LiteralPath $destination -Force -Recurse | Where-Object { $_.Attributes -band [IO.FileAttributes]::ReparsePoint }).Count) {
        throw 'Папка лицензий не должна содержать ссылки или точки повторного анализа.'
    }
    $unchanged = @(Get-ChildItem -LiteralPath $destination -Force -Recurse -File).Count -eq $files.Count
    $expectedFolders = @{}
    foreach ($file in $files) {
        for ($folder = Split-Path -Parent $file.Target; $folder; $folder = Split-Path -Parent $folder) { $expectedFolders[$folder] = $true }
    }
    if (@(Get-ChildItem -LiteralPath $destination -Force -Recurse -Directory | Where-Object {
        -not $expectedFolders.ContainsKey($_.FullName.Substring($destination.Length + 1))
    }).Count) { $unchanged = $false }
    $sha256 = [Security.Cryptography.SHA256]::Create()
    try {
        foreach ($file in $files) {
            $target = Join-Path $destination $file.Target
            if (-not $unchanged -or -not (Test-Path -LiteralPath $target -PathType Leaf)) { $unchanged = $false; break }
            $expected = [BitConverter]::ToString($sha256.ComputeHash($file.Bytes)).Replace('-', '')
            if ((Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash -ne $expected) { $unchanged = $false; break }
        }
    } finally { $sha256.Dispose() }
    if ($unchanged) { Write-Host "Лицензии поставки: $($files.Count) файлов, изменений нет."; return }
    # Путь проверен выше. Вся папка принадлежит этому сценарию и пересоздаётся без устаревших файлов.
    Remove-Item -LiteralPath $destination -Recurse -Force
}
foreach ($file in $files) {
    $target = Join-Path $destination $file.Target
    [void][IO.Directory]::CreateDirectory((Split-Path -Parent $target))
    [IO.File]::WriteAllBytes($target, $file.Bytes)
}
Write-Host "Лицензии поставки: $($files.Count) файлов."
