# Размер указателя в ролике при разных параметрах Windows: увеличенный указатель и масштаб экрана.
# Меняет параметры Windows, поэтому только для одноразовой машины CI. На своём компьютере размер ставят
# в параметрах Windows вручную и запускают тест pointer_is_as_large: он ничего не меняет.
param([string]$Exe = 'build\bin\Release\engine_tests\engine_tests.exe', [string]$Report = 'artifacts\pointer-size.txt')
$ErrorActionPreference = 'Stop'
Add-Type -Namespace Sk -Name Pointer -MemberDefinition @'
[StructLayout(LayoutKind.Sequential)] public struct Keys { public uint size, flags, max, time, ctrl, r1, r2; }
[DllImport("user32.dll")] public static extern bool SystemParametersInfoW(uint what, uint n, IntPtr p, uint flags);
[DllImport("user32.dll", EntryPoint = "SystemParametersInfoW")] static extern bool Spi(uint what, uint n, ref Keys k, uint flags);
[DllImport("user32.dll")] public static extern void mouse_event(uint f, int x, int y, uint d, IntPtr e);
// У машины без мыши Windows прячет указатель; управление им с клавиатуры возвращает его на экран.
public static bool Show() { var k = new Keys(); k.size = 28; Spi(0x36, 28, ref k, 0); k.flags |= 3; return Spi(0x37, 28, ref k, 0); }
'@
if (-not [Sk.Pointer]::Show()) { Write-Host 'Указатель с клавиатуры не включился' }
New-Item -ItemType Directory -Force (Split-Path $Report) | Out-Null
$failed = 0; $all = @()
function Run-Pointer([string]$title, [string]$test) {
    $text = & $Exe $test 2>&1 | ForEach-Object { "$_" }; $code = $LASTEXITCODE
    if ($code -ne 0 -or $text -match 'ПРОПУСК') { $script:failed++ };  # без сравнения размер не проверен
    $script:all += "== $title, код $code"; $script:all += $text
}
foreach ($percent in 100, 125, 150) {
    try { & (Join-Path $PSScriptRoot 'set-scale.ps1') -Percent $percent } catch { Write-Host "ПРОПУСК масштаба $percent %: $_"; if ($percent -eq 100) { $failed++ }; continue }
    foreach ($size in 32, 48, 80, 128) {
        # Тот же вызов делает ползунок «Размер указателя» в параметрах Windows.
        [void][Sk.Pointer]::SystemParametersInfoW(0x2029, 0, [IntPtr]$size, 3); Start-Sleep -Milliseconds 700
        [Sk.Pointer]::mouse_event(1, 2, 0, 0, [IntPtr]::Zero)
        Run-Pointer "масштаб $percent %, размер $size" 'pointer_is_as_large'
    }
    $env:SK_TEST_POINTER = '1'; try { Run-Pointer "масштаб $percent %, размер меняется на ходу" 'pointer_follows_new_size' } finally { $env:SK_TEST_POINTER = $null }
}
$all | Out-File $Report -Encoding utf8; $all | ForEach-Object { Write-Host $_ }
if ($failed) { throw "Размер указателя расходится: $failed" }
