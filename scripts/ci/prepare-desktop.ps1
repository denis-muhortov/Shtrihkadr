# Только для одноразовой машины CI: убрать окно первого входа и поставить 1920 × 1080.
$ErrorActionPreference = 'Stop'
$key = 'HKLM:\SOFTWARE\Policies\Microsoft\Windows\OOBE'
New-Item -Path $key -Force | Out-Null
New-ItemProperty -Path $key -Name DisablePrivacyExperience -Value 1 -PropertyType DWord -Force | Out-Null
Get-Process WWAHost, CloudExperienceHost -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
Set-DisplayResolution -Width 1920 -Height 1080 -Force

# Мыши у машины нет, и Windows прячет курсор. Режим «Управление с клавиатуры» возвращает его на экран.
Add-Type -TypeDefinition @'
using System; using System.Runtime.InteropServices;
public static class PointerSetup {
    [StructLayout(LayoutKind.Sequential)] struct MouseKeys { public uint Size, Flags, MaxSpeed, TimeToMaxSpeed, CtrlSpeed, Reserved1, Reserved2; }
    [DllImport("user32.dll", EntryPoint = "SystemParametersInfoW", SetLastError = true)]
    static extern bool Set(uint action, uint size, ref MouseKeys data, uint save);
    public static bool ShowCursor() {
        var keys = new MouseKeys { Flags = 3, MaxSpeed = 40, TimeToMaxSpeed = 1000 }; keys.Size = (uint)Marshal.SizeOf(typeof(MouseKeys));
        return Set(0x37, keys.Size, ref keys, 3);
    }
}
'@
Write-Host "Курсор без мыши: $([PointerSetup]::ShowCursor())"
