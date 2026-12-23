# Только для одноразовой машины CI: убрать окно первого входа и поставить 1920 × 1080.
$ErrorActionPreference = 'Stop'
$key = 'HKLM:\SOFTWARE\Policies\Microsoft\Windows\OOBE'
New-Item -Path $key -Force | Out-Null
New-ItemProperty -Path $key -Name DisablePrivacyExperience -Value 1 -PropertyType DWord -Force | Out-Null
Get-Process WWAHost, CloudExperienceHost -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
# В Windows 11 программам по умолчанию разрешено захватывать экран без жёлтой рамки. На сервере разрешения нет.
$store = 'Microsoft\Windows\CurrentVersion\CapabilityAccessManager\ConsentStore\graphicsCaptureWithoutBorder'
foreach ($key in "HKLM:\SOFTWARE\$store", "HKCU:\Software\$store", "HKCU:\Software\$store\NonPackaged") {
    try {
        if (-not (Test-Path $key)) { New-Item -Path $key -Force | Out-Null }
        New-ItemProperty -Path $key -Name Value -Value 'Allow' -PropertyType String -Force | Out-Null
    } catch { Write-Host "Разрешение на захват без рамки не записано в ${key}: $($_.Exception.Message)" }
}
Set-DisplayResolution -Width 1920 -Height 1080 -Force
