# ВРЕМЕННЫЙ ОПЫТ: какая операция Windows оставляет дескрипторы. Каждая повторяется в этом же процессе powershell.
param([int]$Times = 50, [switch]$StartMmcss)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\..\handles\types.ps1"
Add-Type -TypeDefinition @'
using System; using System.Runtime.InteropServices; using System.Threading;
public static class Ops {
    [DllImport("mfplat.dll")] static extern int MFStartup(int version, int flags);
    [DllImport("mfplat.dll")] static extern int MFShutdown();
    [DllImport("mfplat.dll", CharSet = CharSet.Unicode)] static extern int MFRegisterPlatformWithMMCSS(string name, ref int task, int priority);
    [DllImport("mfplat.dll")] static extern int MFUnregisterPlatformFromMMCSS();
    [DllImport("avrt.dll", CharSet = CharSet.Unicode, SetLastError = true)] static extern IntPtr AvSetMmThreadCharacteristicsW(string name, ref int index);
    [DllImport("avrt.dll")] static extern bool AvRevertMmThreadCharacteristics(IntPtr task);
    [DllImport("d3d11.dll")] static extern int D3D11CreateDevice(IntPtr adapter, int driver, IntPtr software, uint flags, IntPtr levels, uint count, uint sdk, out IntPtr device, IntPtr level, IntPtr context);
    public static int Last, Off;
    public static void Pump(string what, int times) {
        var thread = new Thread(() => {
            bool held = what == "mmcss" || what == "mmcss-held";
            if (held) MFStartup(0x20070, 1);
            for (int i = 0; i < times; i++) {
                int task = 0;
                if (what == "startup") { Last = MFStartup(0x20070, 1); MFShutdown(); }
                else if (what == "mmcss") { Last = MFRegisterPlatformWithMMCSS("Capture", ref task, 0); if (Last >= 0) Off = MFUnregisterPlatformFromMMCSS(); }
                else if (what == "startup+mmcss") { MFStartup(0x20070, 1); Last = MFRegisterPlatformWithMMCSS("Capture", ref task, 0); if (Last >= 0) Off = MFUnregisterPlatformFromMMCSS(); MFShutdown(); }
                else if (what == "avrt") { IntPtr h = AvSetMmThreadCharacteristicsW("Capture", ref task); Last = h == IntPtr.Zero ? Marshal.GetLastWin32Error() : 0; if (h != IntPtr.Zero) AvRevertMmThreadCharacteristics(h); }
                else if (what == "d3d11") { IntPtr device; Last = D3D11CreateDevice(IntPtr.Zero, 1, IntPtr.Zero, 0x20, IntPtr.Zero, 0, 7, out device, IntPtr.Zero, IntPtr.Zero); if (Last >= 0) Marshal.Release(device); }
                Thread.Sleep(5);
            }
            if (held) MFShutdown();
        });
        thread.Start(); thread.Join();
    }
}
'@
$me = [Diagnostics.Process]::GetCurrentProcess()
$system = Get-CimInstance Win32_OperatingSystem; Write-Host "Windows $($system.Version), $($system.Caption), $env:PROCESSOR_ARCHITECTURE"
Get-CimInstance Win32_VideoController | ForEach-Object { Write-Host "Видеокарта: $($_.Name)" }
function Round([string]$title) {
    Write-Host "== $title. Служба MMCSS: $((Get-Service MMCSS -ErrorAction SilentlyContinue).Status), запуск $((Get-Service MMCSS -ErrorAction SilentlyContinue).StartType)"
    foreach ($what in 'empty', 'startup', 'mmcss', 'startup+mmcss', 'avrt', 'd3d11') {
        [Ops]::Last = 0; [Ops]::Off = 0; [Ops]::Pump($what, 5); Start-Sleep -Milliseconds 500
        [GC]::Collect(); [GC]::WaitForPendingFinalizers(); $before = [HandleTypes]::Count($me.Handle); if ($what -eq 'mmcss') { [void][HandleTypes]::StartTrace($me.Handle) }
        [Ops]::Pump($what, $Times); Start-Sleep -Seconds 1; [GC]::Collect(); [GC]::WaitForPendingFinalizers(); $after = [HandleTypes]::Count($me.Handle)
        Write-Host ('{0}: {1} раз, ответ 0x{2:X8} / 0x{3:X8}; {4}' -f $what, $Times, [Ops]::Last, [Ops]::Off, [HandleTypes]::Growth($before, $after))
        if ($what -eq 'mmcss') {
            $m = @([Diagnostics.Process]::GetCurrentProcess().Modules)
            [HandleTypes]::Held($me.Handle, [long[]]@($m | ForEach-Object { $_.BaseAddress.ToInt64() }), [long[]]@($m | ForEach-Object { $_.ModuleMemorySize }), [string[]]@($m | ForEach-Object ModuleName)) | Select-Object -First 5 | ForEach-Object { Write-Host "    $_" }
            [void][HandleTypes]::StopTrace($me.Handle)
        }
    }
}
Round 'как есть'
if ((Get-Service MMCSS -ErrorAction SilentlyContinue).Status -ne 'Running') {
    try { Set-Service MMCSS -StartupType Automatic; Start-Service MMCSS; Round 'после запуска MMCSS' } catch { Write-Host "MMCSS не запустилась: $($_.Exception.Message)" }
}
exit 0
