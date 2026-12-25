# Проверка содержимого unsigned MSIX до отправки в Partner Center. Не устанавливает пакет.
[CmdletBinding()]
param([Parameter(Mandatory=$true)][string]$Package)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$path = (Resolve-Path -LiteralPath $Package).Path
$tools = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10\bin\10.0.26100.0\x64'
$check = Join-Path $root ('.tmp\store102\check-' + [guid]::NewGuid().ToString('N').Substring(0,8))
[void](New-Item -ItemType Directory -Path $check)
$payload = "$check\payload"
& "$tools\makeappx.exe" unpack /p $path /d $payload /o | Out-Null
if ($LASTEXITCODE) { throw "MakeAppx unpack: $LASTEXITCODE" }
function Assert-StoreCondition([bool]$value, [string]$label) {
    if (!$value) { throw "MSIX: $label" }
}
function Require-StoreFile([string]$name) {
    $f = Join-Path $payload $name
    Assert-StoreCondition ((Test-Path -LiteralPath $f -PathType Leaf) -and (Get-Item -LiteralPath $f).Length -gt 0) $name
}
$manifest = [xml][IO.File]::ReadAllText("$payload\AppxManifest.xml")
$manifestRoot = $manifest.Package
$id = $manifestRoot.Identity
$official = ([xml][IO.File]::ReadAllText("$root\installer\store\Package.appxmanifest")).Package
$version = ([xml][IO.File]::ReadAllText("$root\msbuild\Versions.props")).Project.PropertyGroup.SkVersion.InnerText
Assert-StoreCondition ($id.Name -ceq $official.Identity.Name -and $id.Publisher -ceq $official.Identity.Publisher) 'Identity'
Assert-StoreCondition ($id.Version -ceq "$version.0" -and $id.ProcessorArchitecture -eq 'x64') 'Version or architecture'
Assert-StoreCondition ($manifestRoot.Properties.PublisherDisplayName -ceq $official.Properties.PublisherDisplayName) 'Publisher'
Assert-StoreCondition ($manifestRoot.Resources.Resource.Language -eq 'ru-RU') 'Language'
$desktop = @($manifestRoot.Dependencies.TargetDeviceFamily | Where-Object Name -eq 'Windows.Desktop')
Assert-StoreCondition (@($manifestRoot.Dependencies.TargetDeviceFamily).Count -eq 1 -and $desktop.Count -eq 1 -and $desktop[0].MinVersion -eq '10.0.19041.0') 'Windows.Desktop'
$app = $manifestRoot.Applications.Application
Assert-StoreCondition ($app.Executable -ceq 'Shtrihkadr.exe' -and $app.EntryPoint -ceq 'Windows.FullTrustApplication') 'Entry'
$ext = $app.Extensions.Extension
Assert-StoreCondition ($ext.Category -eq 'windows.startupTask' -and $ext.StartupTask.TaskId -eq 'ShtrihkadrLogin' -and
    $ext.StartupTask.Enabled -eq 'false' -and $ext.Parameters -ceq '--login') 'StartupTask'
$caps = @($manifestRoot.Capabilities.ChildNodes | Where-Object NodeType -eq 'Element' | ForEach-Object { $_.GetAttribute('Name') })
Assert-StoreCondition (!(Compare-Object @('runFullTrust','graphicsCaptureWithoutBorder','microphone') $caps)) 'Capabilities'
foreach ($file in 'Shtrihkadr.exe','resources.pri','Microsoft.ui.xaml.dll','Microsoft.WindowsAppRuntime.dll','Microsoft.UI.dll','AppxBlockMap.xml') {
    Require-StoreFile $file
}
$forbidden = @(Get-ChildItem -LiteralPath $payload -Recurse -File | Where-Object {
    $_.Extension -in '.pdb','.lib','.exp','.ilk','.key','.pfx','.pem','.log','.cpp','.h','.ps1','.p7x' -or
    $_.Name -in 'settings.json','history.json','.env'
})
Assert-StoreCondition ($forbidden.Count -eq 0) 'Unexpected development, signing or user files'
$exe = [IO.File]::ReadAllBytes("$payload\Shtrihkadr.exe")
foreach ($encoding in [Text.Encoding]::ASCII,[Text.Encoding]::Unicode) {
    $body = $encoding.GetString($exe)
    Assert-StoreCondition (!$body.Contains($env:USERPROFILE) -and !$body.Contains($root)) 'Embedded build paths'
}
$art = @(Get-ChildItem -LiteralPath "$root\assets\brand" -Filter '*.svg' -File)
Assert-StoreCondition ($art.Count -gt 0) 'No brand assets'
foreach ($svg in $art) {
    $file = "assets\brand\$($svg.Name)"
    Require-StoreFile $file
    Assert-StoreCondition ((Get-FileHash $svg.FullName).Hash -eq (Get-FileHash "$payload\$file").Hash) $file
}
# Папку licenses собирает copy-installer-licenses.ps1. Тексты проекта сверяются с корнем репозитория.
$props = ([xml][IO.File]::ReadAllText("$root\msbuild\Versions.props")).Project.PropertyGroup
$web = "microsoft.web.webview2\$($props.SkWebView2Version)"
$legal = @('LICENSE','THIRD_PARTY_NOTICES.md',"microsoft.windows.cppwinrt\$($props.SkCppWinRTVersion)\LICENSE","$web\LICENSE.txt","$web\NOTICE.txt")
foreach ($part in 'winui','base','foundation','interactiveexperiences') {
    $legal += "microsoft.windowsappsdk.$part\$($props.SkWinUIVersion)\license.txt"
    if ($part -in 'winui','base') { $legal += "microsoft.windowsappsdk.$part\$($props.SkWinUIVersion)\NOTICE.txt" }
}
foreach ($name in $legal) { Require-StoreFile "licenses\$name" }
foreach ($name in 'LICENSE','THIRD_PARTY_NOTICES.md') {
    Assert-StoreCondition ((Get-FileHash "$root\$name").Hash -eq (Get-FileHash "$payload\licenses\$name").Hash) "licenses\$name"
}
& "$tools\makepri.exe" dump /if "$payload\resources.pri" /of "$check\resources.xml" /o | Out-Null
if ($LASTEXITCODE) { throw "MakePri dump: $LASTEXITCODE" }
$pri = [IO.File]::ReadAllText("$check\resources.xml")
$uri = 'ms-resource://' + $id.Name + '/Files/'
$pages = @(Get-ChildItem "$root\src\app" -Filter '*.xaml' -Recurse -File | Where-Object FullName -NotMatch '\\(Generated Files|obj)\\')
Assert-StoreCondition ($pages.Count -ge 13) 'XAML inputs'
foreach ($page in $pages) {
    $rel = $page.FullName.Substring("$root\src\app\".Length).Replace('\','/').Replace('.xaml','.xbf')
    Assert-StoreCondition ($pri.Contains($uri+$rel)) "PRI $rel"
}
Add-Type -AssemblyName System.Drawing
foreach ($logo in $manifestRoot.Properties.Logo,$app.VisualElements.Square44x44Logo,$app.VisualElements.Square150x150Logo) {
    Assert-StoreCondition ($pri.Contains($uri+$logo.Replace('\','/'))) "PRI $logo"
    $base = @{StoreLogo=50; Square150x150Logo=150; Square44x44Logo=44}[[IO.Path]::GetFileNameWithoutExtension($logo)]
    foreach ($scale in 100,125,150,200,400) {
        $name = $logo.Replace('.png',".scale-$scale.png")
        Require-StoreFile $name
        $png = [Drawing.Image]::FromFile("$payload\$name")
        try { Assert-StoreCondition ($png.Width -eq $png.Height -and $png.Width -eq [Math]::Ceiling($base*$scale/100.0)) $name }
        finally { $png.Dispose() }
    }
}
Write-Host "PASS Store $($id.Version) x64. PRI XAML: $($pages.Count), SVG: $($art.Count), logos: 15, licenses: $($legal.Count). Installation not performed."
