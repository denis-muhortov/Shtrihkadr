# Растут ли дескрипторы от записи к записи. Одна методика для CI, рабочего ПК и самопроверки. Подключается точкой.
# Середины пятёрок через каждые 10 циклов и типичный прирост между ними. Утечка растёт на каждом отрезке,
# а разовое выделение памяти системой даёт одну ступеньку. Пороги: полдескриптора за запись и 40 за весь ряд.
function Measure-HandleGrowth([int[]]$handles) {
    if ($handles.Count -lt 50) { throw "Нужно 50 замеров, получено $($handles.Count)" }
    $levels = @(5, 15, 25, 35, 45 | ForEach-Object { @($handles[$_..($_ + 4)] | Sort-Object)[2] })
    $steps = @(1..4 | ForEach-Object { $levels[$_] - $levels[$_ - 1] } | Sort-Object)
    $pace = ($steps[1] + $steps[2]) / 2; $edges = $levels[4] - $levels[0]
    [pscustomobject]@{ Levels = $levels; Pace = $pace; Edges = $edges; Steady = ($pace -lt 5 -and $edges -lt 40) }
}
