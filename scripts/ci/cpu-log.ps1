# Раз в несколько секунд пишет, какие процессы заняли процессор. Помогает отличить нагрузку программы от нагрузки машины.
param([Parameter(Mandatory)][string]$Path, [int]$Period = 5)
$cores = [Environment]::ProcessorCount; $before = @{}; $last = [Diagnostics.Stopwatch]::StartNew()
"Ядер: $cores. Доли в процентах от всей машины." | Set-Content $Path -Encoding UTF8
while ($true) {
    $span = $last.Elapsed.TotalSeconds; $last.Restart(); $now = @{}; $rows = @()
    foreach ($p in Get-Process) {
        if ($null -eq $p.CPU) { continue }
        $now[$p.Id] = [double]$p.CPU
        if ($before.ContainsKey($p.Id)) { $rows += [pscustomobject]@{ Name = "$($p.Name)#$($p.Id)"; Share = 100 * ($now[$p.Id] - $before[$p.Id]) / $span / $cores } }
    }
    if ($rows) {
        $top = $rows | Sort-Object Share -Descending | Select-Object -First 7 | ForEach-Object { '{0} {1:n0}' -f $_.Name, $_.Share }
        '{0:HH:mm:ss} всего {1:n0}: {2}' -f (Get-Date), ($rows | Measure-Object Share -Sum).Sum, ($top -join ', ') | Add-Content $Path -Encoding UTF8
    }
    $before = $now; Start-Sleep $Period
}
