# Сценарии приёмки A01–A20 из docs\PRODUCT.md, которые можно выполнить на одноразовой машине CI.
# Только для неё: сценарии завершают программу посреди записи, меняют папки, устройства звука и настройки Windows.
# Нужны установленная программа (start-check.ps1 -Setup) и build\probe\media_probe.exe. Отчёт: artifacts\acceptance.
# Пример: ui-acceptance.ps1 -Topic session -Only 'A06', 'A12 · Проп'
param([string[]]$Topic = @('capture', 'session', 'settings', 'keyboard', 'editor', 'folders', 'review', 'long'), [string[]]$Only = @())
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\ui-lib.ps1"
$out = New-Item -ItemType Directory -Force artifacts\acceptance
. "$PSScriptRoot\ui-scene.ps1"
foreach ($name in $Topic) { . "$PSScriptRoot\acceptance\$name.ps1" }
Finish-Checks
