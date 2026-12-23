# Масштаб основного монитора в процентах: сценарий A04 при 150 %. Только для одноразовой машины CI.
# Типы запросов -3 и -4 функции DisplayConfig не документированы, поэтому отказ даёт ошибку, а не молчание.
param([int]$Percent = 150)
$ErrorActionPreference = 'Stop'
Add-Type -TypeDefinition @'
using System; using System.Runtime.InteropServices;
public static class SkScale {
    [StructLayout(LayoutKind.Sequential)] public struct Header { public int type, size; public uint low; public int high; public uint id; }
    [StructLayout(LayoutKind.Sequential)] public struct Range { public Header header; public int min, cur, max; }
    [StructLayout(LayoutKind.Sequential)] public struct Step { public Header header; public int step; }
    [StructLayout(LayoutKind.Sequential, Size = 72)] public struct Path { public uint low; public int high; public uint sourceId; }
    [StructLayout(LayoutKind.Sequential, Size = 64)] public struct Mode { public uint type; }
    [DllImport("user32.dll")] static extern int GetDisplayConfigBufferSizes(uint flags, out uint paths, out uint modes);
    [DllImport("user32.dll")] static extern int QueryDisplayConfig(uint flags, ref uint paths, [Out] Path[] path, ref uint modes, [Out] Mode[] mode, IntPtr topology);
    [DllImport("user32.dll")] static extern int DisplayConfigGetDeviceInfo(ref Range data);
    [DllImport("user32.dll")] static extern int DisplayConfigSetDeviceInfo(ref Step data);
    // 0 — установлен, -1 — такого масштаба монитор не предлагает, иначе код ошибки Windows.
    public static int Set(int percent) {
        int[] scales = { 100, 125, 150, 175, 200 }; uint paths, modes;
        int error = GetDisplayConfigBufferSizes(2, out paths, out modes); if (error != 0) return error;
        var p = new Path[paths]; var m = new Mode[modes];
        error = QueryDisplayConfig(2, ref paths, p, ref modes, m, IntPtr.Zero); if (error != 0) return error;
        var range = new Range(); range.header = new Header { type = -3, size = Marshal.SizeOf(typeof(Range)), low = p[0].low, high = p[0].high, id = p[0].sourceId };
        error = DisplayConfigGetDeviceInfo(ref range); if (error != 0) return error;
        // Шаги считаются от рекомендуемого масштаба: min — это шаг, соответствующий 100 %.
        int index = Array.IndexOf(scales, percent), step = range.min + index; if (index < 0 || step > range.max) return -1;
        var set = new Step(); set.header = range.header; set.header.type = -4; set.header.size = Marshal.SizeOf(typeof(Step)); set.step = step;
        return DisplayConfigSetDeviceInfo(ref set);
    }
}
'@
$code = [SkScale]::Set($Percent)
if ($code -ne 0) { throw "Масштаб $Percent % не установлен: $code" }
Write-Host "Масштаб экрана: $Percent %"
