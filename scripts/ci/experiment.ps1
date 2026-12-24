# ВРЕМЕННЫЙ ОПЫТ: какую картинку указателя отдаёт Windows при увеличенном размере.
$ErrorActionPreference = 'Stop'
Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @'
using System; using System.Drawing; using System.Drawing.Imaging; using System.Runtime.InteropServices; using System.Text;
public static class Cur {
    [StructLayout(LayoutKind.Sequential)] public struct POINT { public int x, y; }
    [StructLayout(LayoutKind.Sequential)] public struct CURSORINFO { public int size, flags; public IntPtr cursor; public POINT at; }
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)] public struct ICONINFOEX { public int size; public bool icon; public int hx, hy; public IntPtr mask, color; public ushort id;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 260)] public string module; [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 260)] public string name; }
    [StructLayout(LayoutKind.Sequential)] struct BITMAP { public int type, w, h, stride; public ushort planes, bits; public IntPtr data; }
    [StructLayout(LayoutKind.Sequential)] struct MOUSEKEYS { public uint size, flags, max, time, ctrl, r1, r2; }
    [DllImport("user32.dll")] static extern bool SetProcessDpiAwarenessContext(IntPtr c);
    [DllImport("user32.dll")] static extern bool GetCursorInfo(ref CURSORINFO i);
    [DllImport("user32.dll", CharSet = CharSet.Unicode, SetLastError = true)] static extern bool GetIconInfoExW(IntPtr c, ref ICONINFOEX i);
    [DllImport("gdi32.dll", CharSet = CharSet.Unicode)] static extern int GetObjectW(IntPtr h, int n, ref BITMAP b);
    [DllImport("gdi32.dll")] static extern bool DeleteObject(IntPtr h);
    [DllImport("user32.dll")] static extern IntPtr LoadCursorW(IntPtr m, IntPtr id);
    [DllImport("user32.dll", SetLastError = true)] static extern IntPtr LoadImageW(IntPtr m, IntPtr id, uint type, int w, int h, uint flags);
    [DllImport("user32.dll", SetLastError = true)] static extern IntPtr CopyImage(IntPtr h, uint type, int w, int hh, uint flags);
    [DllImport("user32.dll")] static extern bool DrawIconEx(IntPtr dc, int x, int y, IntPtr icon, int w, int h, uint step, IntPtr brush, uint flags);
    [DllImport("user32.dll", SetLastError = true)] public static extern bool SystemParametersInfoW(uint what, uint n, IntPtr p, uint flags);
    [DllImport("user32.dll", EntryPoint = "SystemParametersInfoW")] static extern bool SpiKeys(uint what, uint n, ref MOUSEKEYS k, uint flags);
    [DllImport("user32.dll")] public static extern int GetSystemMetrics(int i);
    [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
    [DllImport("user32.dll")] static extern void mouse_event(uint f, int x, int y, uint d, IntPtr e);
    public static void Aware() { SetProcessDpiAwarenessContext(new IntPtr(-4)); }
    public static void Move(int dx) { mouse_event(1, dx, 0, 0, IntPtr.Zero); }
    public static bool ShowPointer() { var k = new MOUSEKEYS(); k.size = 28; SpiKeys(0x36, 28, ref k, 0); k.flags |= 3; return SpiKeys(0x37, 28, ref k, 0); }
    static string Drawn(IntPtr c, int side) {  // сколько места занимает сам рисунок
        using (var b = new Bitmap(side, side, PixelFormat.Format32bppArgb)) {
            using (var g = Graphics.FromImage(b)) { g.Clear(Color.Magenta); IntPtr dc = g.GetHdc(); DrawIconEx(dc, 0, 0, c, 0, 0, 0, IntPtr.Zero, 3); g.ReleaseHdc(dc); }
            int l = side, t = side, r = -1, d = -1; int key = Color.Magenta.ToArgb();
            for (int y = 0; y < side; y++) for (int x = 0; x < side; x++) if (b.GetPixel(x, y).ToArgb() != key) { l = Math.Min(l, x); t = Math.Min(t, y); r = Math.Max(r, x); d = Math.Max(d, y); }
            return r < 0 ? "пусто" : (r - l + 1) + "x" + (d - t + 1);
        }
    }
    public static string Describe(IntPtr c) {
        if (c == IntPtr.Zero) return "нет (" + Marshal.GetLastWin32Error() + ")";
        var i = new ICONINFOEX(); i.size = Marshal.SizeOf(typeof(ICONINFOEX)); if (!GetIconInfoExW(c, ref i)) return "GetIconInfoEx " + Marshal.GetLastWin32Error();
        var b = new BITMAP(); GetObjectW(i.color != IntPtr.Zero ? i.color : i.mask, Marshal.SizeOf(typeof(BITMAP)), ref b); DeleteObject(i.mask); if (i.color != IntPtr.Zero) DeleteObject(i.color);
        string module = i.module == null ? "" : System.IO.Path.GetFileName(i.module);
        return c.ToString("X") + " картинка " + b.w + "x" + b.h + " цвет " + (i.color != IntPtr.Zero) + " точка " + i.hx + "," + i.hy + " рисунок " + Drawn(c, 300) + " id " + i.id + " модуль «" + module + "» имя «" + i.name + "»";
    }
    public static string Shown() { var i = new CURSORINFO(); i.size = Marshal.SizeOf(typeof(CURSORINFO)); GetCursorInfo(ref i); return "флаги " + i.flags + " " + Describe(i.cursor); }
    public static string Load() { return Describe(LoadCursorW(IntPtr.Zero, new IntPtr(32512))); }
    public static string Load(int s, uint flags) { return Describe(LoadImageW(IntPtr.Zero, new IntPtr(32512), 2, s, s, flags)); }
    public static IntPtr Current() { var i = new CURSORINFO(); i.size = Marshal.SizeOf(typeof(CURSORINFO)); GetCursorInfo(ref i); return i.cursor != IntPtr.Zero ? i.cursor : LoadCursorW(IntPtr.Zero, new IntPtr(32512)); }
    public static string Copy(int s, uint flags) { return Describe(CopyImage(Current(), 2, s, s, flags)); }
}
'@
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
[Cur]::Aware(); $key = 'HKCU:\Control Panel\Cursors'
function Look([string]$title) {
    [void][Cur]::SetCursorPos(400, 400); [Cur]::Move(3); Start-Sleep -Milliseconds 600; $p = Get-ItemProperty $key
    Write-Host "== $title. CursorBaseSize $($p.CursorBaseSize), Arrow «$([IO.Path]::GetFileName([string]$p.Arrow))», SM_CXCURSOR $([Cur]::GetSystemMetrics(13))"
    Write-Host "GetCursorInfo: $([Cur]::Shown())"; Write-Host "LoadCursor: $([Cur]::Load())"
    foreach ($s in 32, 48, 80, 128) { Write-Host "LoadImage $s`: $([Cur]::Load($s, 0)) | shared $([Cur]::Load($s, 0x8000)) "; Write-Host "CopyImage $s`: ресурс $([Cur]::Copy($s, 0x4000)) | копия $([Cur]::Copy($s, 0))" }
    $b = New-Object System.Drawing.Bitmap 400, 400; $g = [System.Drawing.Graphics]::FromImage($b); $g.CopyFromScreen(300, 300, 0, 0, $b.Size); $g.Dispose(); New-Item -ItemType Directory -Force artifacts | Out-Null; $b.Save("artifacts\$title.png")
}
Get-CimInstance Win32_OperatingSystem | ForEach-Object { Write-Host "$($_.Caption) $($_.Version)" }
Look 'как-есть'; Write-Host "Показать указатель: $([Cur]::ShowPointer())"; Look 'клавиши-мыши'
Write-Host "Схема aero_arrow: $(Test-Path "$env:SystemRoot\Cursors\aero_arrow.cur")"
if (-not (Get-ItemProperty $key).Arrow) { Set-ItemProperty $key Arrow "$env:SystemRoot\cursors\aero_arrow.cur"; Write-Host "Схема: $([Cur]::SystemParametersInfoW(0x57, 0, [IntPtr]::Zero, 3))"; Look 'схема-aero' }
Write-Host "Размер 80: $([Cur]::SystemParametersInfoW(0x2029, 0, [IntPtr]80, 3))"; Look 'размер-80'
Write-Host "Размер 128: $([Cur]::SystemParametersInfoW(0x2029, 0, [IntPtr]128, 3))"; Look 'размер-128'
exit 0
