# Операции Windows по одной: какая из них оставляет дескрипторы на этом компьютере. Подключается точкой после types.ps1.
# Работает в самом процессе powershell: программа не запускается, окна, звук и параметры Windows не затрагиваются.
Add-Type -TypeDefinition @'
using System; using System.Collections.Generic; using System.Runtime.InteropServices; using System.Threading;
[ComImport, Guid("7b7166ec-21c7-44ae-b21a-c9ae321ae369"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
interface IDXGIFactory { void a(); void b(); void c(); void d(); [PreserveSig] int EnumAdapters(uint index, out IntPtr adapter); }
public static class Operations {
    [DllImport("mfplat.dll")] static extern int MFStartup(int version, int flags);
    [DllImport("mfplat.dll")] static extern int MFShutdown();
    [DllImport("mfplat.dll", CharSet = CharSet.Unicode)] static extern int MFRegisterPlatformWithMMCSS(string name, ref int task, int priority);
    [DllImport("mfplat.dll")] static extern int MFUnregisterPlatformFromMMCSS();
    [DllImport("dxgi.dll")] static extern int CreateDXGIFactory1(ref Guid id, out IDXGIFactory factory);
    [DllImport("d3d11.dll")] static extern int D3D11CreateDevice(IntPtr adapter, int driver, IntPtr software, uint flags, IntPtr levels, uint count, uint sdk, out IntPtr device, IntPtr level, IntPtr context);
    const int Version = 0x20070, Lite = 1;
    static readonly List<IntPtr> adapters = new List<IntPtr>();
    public static int Status;
    public static int Adapters() {
        if (adapters.Count > 0) return adapters.Count;
        Guid id = typeof(IDXGIFactory).GUID; IDXGIFactory factory; IntPtr adapter;
        if (CreateDXGIFactory1(ref id, out factory) < 0) return 0;
        for (uint i = 0; factory.EnumAdapters(i, out adapter) >= 0; i++) adapters.Add(adapter);
        return adapters.Count;
    }
    static void Once(string what) {
        int task = 0;
        if (what == "запуск Media Foundation") { Status = MFStartup(Version, Lite); MFShutdown(); }
        else if (what == "приоритет MMCSS") { Status = MFRegisterPlatformWithMMCSS("Capture", ref task, 0); if (Status >= 0) MFUnregisterPlatformFromMMCSS(); }
        else if (what.StartsWith("устройство D3D11")) {
            IntPtr device; Status = D3D11CreateDevice(adapters[int.Parse(what.Substring(what.LastIndexOf(' ') + 1)) - 1], 0, IntPtr.Zero, 0x20, IntPtr.Zero, 0, 7, out device, IntPtr.Zero, IntPtr.Zero);
            if (Status >= 0) Marshal.Release(device);
        }
    }
    // Свой поток MTA: так эти вызовы делает и программа.
    public static void Repeat(string what, int times) {
        var thread = new Thread(() => {
            bool hold = what == "приоритет MMCSS"; if (hold) MFStartup(Version, Lite);
            for (int i = 0; i < times; i++) { Once(what); Thread.Sleep(5); }
            if (hold) MFShutdown();
        });
        thread.SetApartmentState(ApartmentState.MTA); thread.Start(); thread.Join();
    }
}
'@
# Строки отчёта: операция, прирост за повторы, код последнего ответа; для растущей операции — кто открыл оставшееся.
function Measure-Operations([int]$Times) {
    $me = [Diagnostics.Process]::GetCurrentProcess(); $what = @('пустой цикл', 'запуск Media Foundation', 'приоритет MMCSS')
    for ($i = 1; $i -le [Operations]::Adapters(); $i++) { $what += "устройство D3D11, адаптер $i" }
    foreach ($name in $what) {
        [Operations]::Status = 0; [Operations]::Repeat($name, 5); [GC]::Collect(); [GC]::WaitForPendingFinalizers(); Start-Sleep -Milliseconds 500
        $before = [HandleTypes]::Count($me.Handle); $first = ($before.Values | Measure-Object -Sum).Sum; [void][HandleTypes]::StartTrace($me.Handle)
        [Operations]::Repeat($name, $Times); [GC]::Collect(); [GC]::WaitForPendingFinalizers(); Start-Sleep -Seconds 1
        $after = [HandleTypes]::Count($me.Handle); $growth = ($after.Values | Measure-Object -Sum).Sum - $first
        '{0}: {1:n2} за повтор ({2}); ответ 0x{3:X8}' -f $name, ($growth / $Times), [HandleTypes]::Growth($before, $after), [Operations]::Status
        if ($growth -ge $Times / 2) {
            $me.Refresh(); $m = @([Diagnostics.Process]::GetCurrentProcess().Modules)
            [HandleTypes]::Held($me.Handle, [long[]]@($m | ForEach-Object { $_.BaseAddress.ToInt64() }), [long[]]@($m | ForEach-Object { $_.ModuleMemorySize }), [string[]]@($m | ForEach-Object ModuleName)) | Select-Object -First 6 | ForEach-Object { "    $_" }
        }
        [void][HandleTypes]::StopTrace($me.Handle)
    }
}
