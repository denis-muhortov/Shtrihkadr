# Тон в устройстве вывода по умолчанию: искусственный сигнал вместо настоящих звуков. Виртуальный кабель стенда
# отдаёт его и в «микрофон». $level — громкость, предел 32767.
$script:Tone = $null
function Start-Tone([int]$hz = 440, [int]$level = 12000) {
    Stop-Tone
    $rate = 48000; $count = $rate * 2  # целое число периодов: повтор без щелчка
    $stream = New-Object System.IO.MemoryStream
    $w = New-Object System.IO.BinaryWriter $stream
    $w.Write([Text.Encoding]::ASCII.GetBytes('RIFF')); $w.Write([int](36 + $count * 2)); $w.Write([Text.Encoding]::ASCII.GetBytes('WAVEfmt '))
    $w.Write([int]16); $w.Write([int16]1); $w.Write([int16]1); $w.Write([int]$rate); $w.Write([int]($rate * 2)); $w.Write([int16]2); $w.Write([int16]16)
    $w.Write([Text.Encoding]::ASCII.GetBytes('data')); $w.Write([int]($count * 2))
    for ($i = 0; $i -lt $count; $i++) { $w.Write([int16]($level * [Math]::Sin(2 * [Math]::PI * $hz * $i / $rate))) }
    $w.Flush(); $stream.Position = 0
    $script:Tone = New-Object System.Media.SoundPlayer $stream
    $script:Tone.PlayLooping()
    Start-Sleep -Milliseconds 500
}
function Stop-Tone { if ($script:Tone) { $script:Tone.Stop(); $script:Tone.Dispose(); $script:Tone = $null } }
