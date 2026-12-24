# Самопроверка методики замера дескрипторов: разовая ступенька проходит, устойчивый рост — нет.
# Ряды «ПК» сняты с версии 1.0.0 на компьютере с видеокартами: методика обязана их отвергать.
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\..\handles\growth.ps1"
$uia = '1405,1408,1411,1414,1417,1421,1424,1431,1436,1439,1442,1446,1449,1449,1453,1456,1459,1462,1465,1468,1471,1474,1477,1480,1483,1486,1489,1492,1495,1495,1498,1503,1506,1505,1508,1511,1514,1517,1520,1523,1526,1529,1532,1535,1538,1541,1544,1547,1550,1553'
$hotkey = '1418,1421,1424,1427,1431,1434,1439,1442,1445,1448,1451,1454,1455,1458,1461,1464,1467,1470,1473,1476,1480,1483,1486,1489,1492,1495,1495,1498,1503,1506,1505,1509,1512,1515,1518,1521,1525,1528,1531,1534,1537,1540,1543,1546,1549,1552,1555,1558,1561,1564'
$cases = @(
    @{ name = 'ровный ряд'; row = @(1..50 | ForEach-Object { 1100 + $_ % 3 }); steady = $true }
    @{ name = 'одна ступенька +30 посередине'; row = @(1..50 | ForEach-Object { 1100 + $(if ($_ -gt 22) { 30 } else { 0 }) }); steady = $true }
    @{ name = 'прогрев в первых пяти циклах'; row = @(1..50 | ForEach-Object { 1100 + 20 * [Math]::Min($_, 5) }); steady = $true }
    @{ name = 'один дескриптор за запись'; row = @(1..50 | ForEach-Object { 1100 + $_ }); steady = $false }
    @{ name = 'один дескриптор за две записи'; row = @(1..50 | ForEach-Object { 1100 + [Math]::Floor($_ / 2) }); steady = $false }
    @{ name = 'ступенька +45'; row = @(1..50 | ForEach-Object { 1100 + $(if ($_ -gt 22) { 45 } else { 0 }) }); steady = $false }
    @{ name = 'ПК, серия UIA'; row = [int[]]($uia -split ','); steady = $false; pace = 30; edges = 116 }
    @{ name = 'ПК, серия WM_HOTKEY'; row = [int[]]($hotkey -split ','); steady = $false; pace = 29; edges = 116 }
)
$bad = 0
foreach ($case in $cases) {
    $g = Measure-HandleGrowth $case.row
    $ok = $g.Steady -eq $case.steady -and (-not $case.pace -or ($g.Pace -eq $case.pace -and $g.Edges -eq $case.edges))
    if (-not $ok) { $bad++ }
    Write-Host ('{0}  {1}: уровни {2}, прирост {3}, между крайними {4}' -f $(if ($ok) { 'ОК  ' } else { 'СБОЙ' }), $case.name, ($g.Levels -join ' → '), $g.Pace, $g.Edges)
}
exit [Math]::Min($bad, 1)
