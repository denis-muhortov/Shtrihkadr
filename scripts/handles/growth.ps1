# Растут ли дескрипторы от записи к записи. Одна методика для CI, рабочего ПК и самопроверки. Подключается точкой.
# Середины пятёрок через каждые 10 циклов и типичный прирост между ними. Утечка растёт на каждом отрезке,
# а разовое выделение памяти системой даёт одну ступеньку. Пороги: полдескриптора за запись и 40 за весь ряд,
# сколько бы записей в нём ни было. Из 50 замеров выходит пять уровней, из 200 — двадцать.
function Measure-HandleGrowth([int[]]$handles) {
    if ($handles.Count -lt 50) { throw "Нужно 50 замеров, получено $($handles.Count)" }
    $levels = @(for ($i = 5; $i + 4 -lt $handles.Count; $i += 10) { @($handles[$i..($i + 4)] | Sort-Object)[2] })
    $steps = @(1..($levels.Count - 1) | ForEach-Object { $levels[$_] - $levels[$_ - 1] } | Sort-Object)
    $half = [Math]::Floor($steps.Count / 2)
    $pace = $(if ($steps.Count % 2) { $steps[$half] } else { ($steps[$half - 1] + $steps[$half]) / 2 }); $edges = $levels[-1] - $levels[0]
    [pscustomobject]@{ Levels = $levels; Pace = $pace; Edges = $edges; Steady = ($pace -lt 5 -and $edges -lt 40) }
}
