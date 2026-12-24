# Сверка кандидата в выпуск по локальному списку Inno Setup. Установка не запускается.
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
[xml]$versions = [IO.File]::ReadAllText("$root\msbuild\Versions.props")
$version = $versions.Project.PropertyGroup.SkVersion.InnerText
$target = "$root\build\installer\Shtrihkadr-Setup-$version-x64"
$app = "$root\build\bin\Release\Shtrihkadr"
$checker = "$root\build\bin\Release\media_check\media_check.exe"
$setup = Get-Item -LiteralPath "$target.exe"
$manifest = Get-Item -LiteralPath "$target.manifest.txt"
$entries = @(Import-Csv -LiteralPath $manifest.FullName -Delimiter ([char]9))
$files = @{}
foreach ($entry in $entries) {
    $file = [IO.Path]::GetFullPath($entry.SourceFilename)
    if ($file -ne $checker -and -not $file.StartsWith("$app\", [StringComparison]::OrdinalIgnoreCase)) {
        throw "Файл вне ожидаемого каталога, строка $($entry.Index)."
    }
    if ($files.ContainsKey($file)) { throw "Повтор файла, строка $($entry.Index)." }
    if (-not $file.StartsWith("$app\licenses\", [StringComparison]::OrdinalIgnoreCase)) {
        $allowed = '.exe', '.dll', '.mui', '.winmd', '.pri', '.xbf', '.svg', '.png', '.html'
        if ([IO.Path]::GetExtension($file) -notin $allowed) { throw "Лишний файл, строка $($entry.Index)." }
        if ($file -like '*.exe' -and $file -notin $checker, "$app\Shtrihkadr.exe", "$app\RestartAgent.exe") {
            throw "Лишний EXE, строка $($entry.Index)."
        }
    }
    if ((Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash -ne $entry.SHA256Sum) {
        throw "Контрольная сумма не совпала, строка $($entry.Index)."
    }
    $files[$file] = $true
}

foreach ($file in $checker, "$app\Shtrihkadr.exe", "$app\Shtrihkadr.pri", "$app\Microsoft.ui.xaml.dll", "$app\Microsoft.WindowsAppRuntime.dll") {
    if (-not $files.ContainsKey($file)) { throw "В установщике отсутствует $([IO.Path]::GetFileName($file))." }
}
foreach ($file in $checker, "$app\Shtrihkadr.exe", $setup.FullName) {
    $info = (Get-Item -LiteralPath $file).VersionInfo
    if ($info.ProductName.Trim() -ne 'Штрихкадр' -or $info.ProductVersion.Trim() -ne $version) {
        throw "Проверьте название и версию $([IO.Path]::GetFileName($file))."
    }
    $bytes = [IO.File]::ReadAllBytes($file)
    foreach ($encoding in [Text.Encoding]::UTF8, [Text.Encoding]::Unicode) {
        $body = $encoding.GetString($bytes)
        foreach ($path in $root, $env:USERPROFILE) {
            if ($body.IndexOf($path, [StringComparison]::OrdinalIgnoreCase) -ge 0) {
                throw "В $([IO.Path]::GetFileName($file)) обнаружен локальный путь."
            }
        }
    }
}

$props = $versions.Project.PropertyGroup
$ui = $props.SkWinUIVersion
$web = "microsoft.web.webview2\$($props.SkWebView2Version)"
$required = @('LICENSE', 'THIRD_PARTY_NOTICES.md', 'InnoSetup\license.txt',
    "microsoft.windows.cppwinrt\$($props.SkCppWinRTVersion)\LICENSE", "$web\LICENSE.txt", "$web\NOTICE.txt")
foreach ($part in 'winui', 'base', 'foundation', 'interactiveexperiences') {
    $required += "microsoft.windowsappsdk.$part\$ui\license.txt"
    if ($part -in 'winui', 'base') { $required += "microsoft.windowsappsdk.$part\$ui\NOTICE.txt" }
}
foreach ($name in $required) {
    if (-not $files.ContainsKey("$app\licenses\$name")) { throw "Нет документа $name." }
}
foreach ($name in 'LICENSE', 'THIRD_PARTY_NOTICES.md') {
    if ((Get-FileHash -LiteralPath "$root\$name").Hash -ne (Get-FileHash -LiteralPath "$app\licenses\$name").Hash) {
        throw "Устаревший документ $name."
    }
}
Write-Host "Штрихкадр $version. Проверено файлов по списку Inno Setup: $($files.Count)."
Write-Host "Authenticode: $((Get-AuthenticodeSignature -LiteralPath $setup.FullName).Status)"
Write-Host "SHA-256 $((Get-FileHash -LiteralPath $setup.FullName -Algorithm SHA256).Hash)"
