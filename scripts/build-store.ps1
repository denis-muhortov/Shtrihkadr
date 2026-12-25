# Windows PowerShell. Изолированная сборка пакета без сертификатов и установки.
[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$run = Join-Path $root ('.tmp\store102\build-' + [guid]::NewGuid().ToString('N').Substring(0,8))
[void](New-Item -ItemType Directory -Path $run)
Write-Host ("Store build " + (Split-Path -Leaf $run))

# Отдельная копия нужна для других параметров Restore, PRI, XAML, PCH и библиотеки движка.
# Копируем исходники с диска, включая ещё не закоммиченные файлы, без .git, obj и результатов сборки.
$extensions = '.cpp','.h','.vcxproj','.props','.manifest','.appxmanifest','.idl','.xaml','.rc','.ico','.svg','.png'
foreach ($directory in 'src','msbuild','tests','assets','installer\store') {
    foreach ($file in Get-ChildItem -LiteralPath (Join-Path $root $directory) -File -Recurse) {
        $relative = $file.FullName.Substring($root.Length+1)
        if ($file.Extension -notin $extensions -or $relative -match '\\(obj|bin|Generated Files)\\') { continue }
        $dest = Join-Path $run $relative
        [void][IO.Directory]::CreateDirectory((Split-Path -Parent $dest))
        Copy-Item -LiteralPath $file.FullName -Destination $dest
    }
}
foreach ($name in 'Shtrihkadr.sln','LICENSE','THIRD_PARTY_NOTICES.md','tools\gen-icons.ps1','scripts\build.ps1','scripts\copy-installer-licenses.ps1') {
    $dest = Join-Path $run $name
    [void][IO.Directory]::CreateDirectory((Split-Path -Parent $dest))
    Copy-Item -LiteralPath (Join-Path $root $name) -Destination $dest
}
$version = ([xml][IO.File]::ReadAllText("$run\msbuild\Versions.props")).Project.PropertyGroup.SkVersion.InnerText
if ($version -notmatch '^[1-9]\d*\.\d+\.\d+$') { throw 'Неверная версия Store' }
$manifest = [xml][IO.File]::ReadAllText("$run\installer\store\Package.appxmanifest")
$manifest.Package.Identity.SetAttribute('Version', "$version.0")
$manifest.Save("$run\src\app\Package.appxmanifest")

# Масштабные варианты значка из утверждённого прозрачного оригинала.
Add-Type -AssemblyName System.Drawing
$assets = "$run\src\app\StoreAssets"
[void][IO.Directory]::CreateDirectory($assets)
$mark = [Drawing.Image]::FromFile("$run\assets\png\mark-1024.png")
try {
    $sizes = @{ StoreLogo = 50; Square44x44Logo = 44; Square150x150Logo = 150 }
    foreach ($name in $sizes.Keys) {
        foreach ($scale in 100,125,150,200,400) {
            $size = [int][Math]::Ceiling($sizes[$name] * $scale / 100.0)
            $img = [Drawing.Bitmap]::new($size, $size)
            $dc = [Drawing.Graphics]::FromImage($img)
            try {
                $dc.InterpolationMode = [Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
                $dc.PixelOffsetMode = [Drawing.Drawing2D.PixelOffsetMode]::HighQuality
                $dc.DrawImage($mark,0,0,$size,$size)
                $img.Save("$assets\$name.scale-$scale.png",[Drawing.Imaging.ImageFormat]::Png)
            } finally { $dc.Dispose(); $img.Dispose() }
        }
    }
} finally { $mark.Dispose() }

$vars = @{}
foreach ($key in 'SkStore','CL_MPCount','NUMBER_OF_PROCESSORS','PreferredToolArchitecture','MSBUILDDISABLENODEREUSE') {
    $vars[$key] = [Environment]::GetEnvironmentVariable($key)
}
try {
    $env:SkStore='true'
    $env:CL_MPCount='2'
    $env:NUMBER_OF_PROCESSORS='2'
    $env:PreferredToolArchitecture='x64'
    $env:MSBUILDDISABLENODEREUSE='1'
    & "$run\scripts\build.ps1" -Configuration Release -Target Shtrihkadr
} finally {
    foreach ($key in $vars.Keys) { [Environment]::SetEnvironmentVariable($key,$vars[$key]) }
}
$packages = @(Get-ChildItem -Path "$run\build\store" -Filter '*.msix' -Recurse -File)
if ($packages.Count -ne 1) { throw 'Ожидался один MSIX для x64' }
& "$PSScriptRoot\check-store.ps1" -Package $packages[0].FullName
$output = Join-Path $root "build\store\Shtrihkadr-$version-x64.msix"
[void][IO.Directory]::CreateDirectory((Split-Path -Parent $output))
Copy-Item -LiteralPath $packages[0].FullName -Destination $output -Force
Write-Host ("MSIX: " + (Split-Path -Leaf $output) + " SHA-256 " + (Get-FileHash -LiteralPath $output).Hash)
