# Преобразует assets/ui/*.svg в заголовок C++ с контурами. Вызывается сборкой приложения.
# Исходники SVG не меняются: цвет задаёт тема, обводки, заливки и скругления сохраняются.
param(
    [Parameter(Mandatory = $true)][string]$Source,
    [Parameter(Mandatory = $true)][string]$Output
)
$ErrorActionPreference = 'Stop'
$inv = [System.Globalization.CultureInfo]::InvariantCulture

function Num([double]$value) { return $value.ToString('0.####', $inv) }
function Attr($node, [string]$name, $default) {
    if ($node.HasAttribute($name)) { return $node.GetAttribute($name) }
    return $default
}
function AttrNum($node, [string]$name, [double]$default) {
    if ($node.HasAttribute($name)) { return [double]::Parse($node.GetAttribute($name), $inv) }
    return $default
}
function EllipsePath([double]$cx, [double]$cy, [double]$rx, [double]$ry) {
    $l = Num ($cx - $rx); $r = Num ($cx + $rx); $y = Num $cy; $a = Num $rx; $b = Num $ry
    return "M$l $y A$a $b 0 1 1 $r $y A$a $b 0 1 1 $l $y Z"
}
function RectPath([double]$x, [double]$y, [double]$w, [double]$h, [double]$rx) {
    if ($rx -le 0) { return "M$(Num $x) $(Num $y) H$(Num ($x + $w)) V$(Num ($y + $h)) H$(Num $x) Z" }
    $a = Num $rx
    return "M$(Num ($x + $rx)) $(Num $y) H$(Num ($x + $w - $rx)) A$a $a 0 0 1 $(Num ($x + $w)) $(Num ($y + $rx))" +
        " V$(Num ($y + $h - $rx)) A$a $a 0 0 1 $(Num ($x + $w - $rx)) $(Num ($y + $h))" +
        " H$(Num ($x + $rx)) A$a $a 0 0 1 $(Num $x) $(Num ($y + $h - $rx))" +
        " V$(Num ($y + $rx)) A$a $a 0 0 1 $(Num ($x + $rx)) $(Num $y) Z"
}

$files = Get-ChildItem -LiteralPath $Source -Filter '*.svg' | Sort-Object Name
if ($files.Count -eq 0) { throw "Нет SVG в $Source" }

$out = New-Object System.Text.StringBuilder
[void]$out.AppendLine('// Создано tools/gen-icons.ps1 из assets/ui. Не редактировать.')
[void]$out.AppendLine('#pragma once')
[void]$out.AppendLine('#include <span>')
[void]$out.AppendLine('#include <string_view>')
[void]$out.AppendLine('namespace sk {')
[void]$out.AppendLine('struct IconPart { std::wstring_view path; float stroke; bool fill; };')
[void]$out.AppendLine('struct IconArt { std::string_view file; std::span<const IconPart> parts; };')
$table = New-Object System.Text.StringBuilder
$index = 0
foreach ($file in $files) {
    [xml]$doc = Get-Content -LiteralPath $file.FullName -Raw -Encoding UTF8
    $svg = $doc.DocumentElement
    if ($svg.GetAttribute('viewBox') -ne '0 0 24 24') { throw "$($file.Name): ожидалась сетка 24 x 24" }
    [void]$out.AppendLine("inline constexpr IconPart kIconParts$index[] = {")
    foreach ($node in $svg.ChildNodes) {
        if ($node.NodeType -ne 'Element') { continue }
        switch ($node.LocalName) {
            'path' { $path = $node.GetAttribute('d') }
            'circle' {
                $r = AttrNum $node 'r' 0
                $path = EllipsePath (AttrNum $node 'cx' 0) (AttrNum $node 'cy' 0) $r $r
            }
            'ellipse' { $path = EllipsePath (AttrNum $node 'cx' 0) (AttrNum $node 'cy' 0) (AttrNum $node 'rx' 0) (AttrNum $node 'ry' 0) }
            'rect' { $path = RectPath (AttrNum $node 'x' 0) (AttrNum $node 'y' 0) (AttrNum $node 'width' 0) (AttrNum $node 'height' 0) (AttrNum $node 'rx' 0) }
            default { throw "$($file.Name): неизвестный элемент $($node.LocalName)" }
        }
        foreach ($name in 'transform', 'opacity', 'fill-rule', 'stroke-dasharray') {
            if ($node.HasAttribute($name)) { throw "$($file.Name): атрибут $name не поддержан" }
        }
        $fill = (Attr $node 'fill' $svg.GetAttribute('fill')) -ne 'none'
        $strokeOn = (Attr $node 'stroke' $svg.GetAttribute('stroke')) -ne 'none'
        $width = AttrNum $node 'stroke-width' ([double]::Parse($svg.GetAttribute('stroke-width'), $inv))
        if (-not $strokeOn) { $width = 0 }
        $strokeText = (Num $width); if ($strokeText -notmatch '\.') { $strokeText += '.0' }
        $path = ($path -replace '\s+', ' ').Trim()
        [void]$out.AppendLine("    {L""$path"", ${strokeText}f, $($fill.ToString().ToLowerInvariant())},")
    }
    [void]$out.AppendLine('};')
    [void]$table.AppendLine("    {""$($file.BaseName)"", kIconParts$index},")
    $index++
}
[void]$out.AppendLine("inline constexpr IconArt kIconArt[] = {")
[void]$out.Append($table.ToString())
[void]$out.AppendLine('};')
[void]$out.AppendLine('}  // namespace sk')

$folder = Split-Path -Parent $Output
if (-not (Test-Path -LiteralPath $folder)) { New-Item -ItemType Directory -Path $folder -Force | Out-Null }
$text = $out.ToString()
if ((Test-Path -LiteralPath $Output) -and ([System.IO.File]::ReadAllText($Output) -eq $text)) { return }
[System.IO.File]::WriteAllText($Output, $text, (New-Object System.Text.UTF8Encoding($false)))
Write-Host "Пиктограммы: $($files.Count) -> $Output"
