#include "monitors.h"

#include <shellscalingapi.h>

#include <algorithm>

#include "../../core/base/text.h"

namespace sk {
namespace {

BOOL CALLBACK collectMonitor(HMONITOR monitor, HDC, LPRECT, LPARAM context) {
    try {
        reinterpret_cast<std::vector<HMONITOR>*>(context)->push_back(monitor);
        return TRUE;
    } catch (...) {
        return FALSE;  // исключение не должно пройти через код Windows
    }
}

Rotation rotationOf(const wchar_t* device) {
    DEVMODEW mode{};
    mode.dmSize = sizeof(mode);
    if (!::EnumDisplaySettingsExW(device, ENUM_CURRENT_SETTINGS, &mode, 0)) return Rotation::Deg0;
    switch (mode.dmDisplayOrientation) {
        case DMDO_90: return Rotation::Deg90;
        case DMDO_180: return Rotation::Deg180;
        case DMDO_270: return Rotation::Deg270;
        default: return Rotation::Deg0;
    }
}

struct DisplayPaths {
    std::vector<DISPLAYCONFIG_PATH_INFO> paths;
    std::vector<DISPLAYCONFIG_MODE_INFO> modes;
};

DisplayPaths activePaths() {
    DisplayPaths result;
    // Конфигурация может измениться между двумя вызовами, поэтому несколько попыток.
    for (int attempt = 0; attempt < 3; ++attempt) {
        UINT32 pathCount = 0, modeCount = 0;
        if (::GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS) break;
        result.paths.resize(pathCount);
        result.modes.resize(modeCount);
        const LONG status = ::QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, result.paths.data(), &modeCount,
                                                 result.modes.data(), nullptr);
        if (status == ERROR_SUCCESS) {
            result.paths.resize(pathCount);
            return result;
        }
        if (status != ERROR_INSUFFICIENT_BUFFER) break;
    }
    result.paths.clear();
    return result;
}

// Имя модели и пути дисплеев, на которые выводится источник с этим именем GDI.
void describeDisplays(const DisplayPaths& config, MonitorInfo& info) {
    for (const DISPLAYCONFIG_PATH_INFO& path : config.paths) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
        source.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        source.header.size = sizeof(source);
        source.header.adapterId = path.sourceInfo.adapterId;
        source.header.id = path.sourceInfo.id;
        if (::DisplayConfigGetDeviceInfo(&source.header) != ERROR_SUCCESS) continue;
        if (::lstrcmpiW(source.viewGdiDeviceName, info.device.c_str()) != 0) continue;

        DISPLAYCONFIG_TARGET_DEVICE_NAME target{};
        target.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
        target.header.size = sizeof(target);
        target.header.adapterId = path.targetInfo.adapterId;
        target.header.id = path.targetInfo.id;
        if (::DisplayConfigGetDeviceInfo(&target.header) != ERROR_SUCCESS) continue;
        if (info.name.empty()) info.name = target.monitorFriendlyDeviceName;
        if (target.monitorDevicePath[0] != L'\0') info.ids.emplace_back(target.monitorDevicePath);
    }
}

}  // namespace

std::vector<MonitorInfo> enumerateMonitors() {
    std::vector<HMONITOR> handles;
    ::EnumDisplayMonitors(nullptr, nullptr, collectMonitor, reinterpret_cast<LPARAM>(&handles));

    const DisplayPaths config = activePaths();
    std::vector<MonitorInfo> monitors;
    for (const HMONITOR handle : handles) {
        MONITORINFOEXW raw{};
        raw.cbSize = sizeof(raw);
        if (!::GetMonitorInfoW(handle, &raw)) continue;  // монитор отключили во время перечисления

        MonitorInfo info;
        info.handle = handle;
        info.device = raw.szDevice;
        describeDisplays(config, info);
        info.bounds = toRect(raw.rcMonitor);
        info.work = toRect(raw.rcWork);
        info.primary = (raw.dwFlags & MONITORINFOF_PRIMARY) != 0;
        info.rotation = rotationOf(raw.szDevice);
        UINT dpiX = 0, dpiY = 0;
        if (SUCCEEDED(::GetDpiForMonitor(handle, MDT_EFFECTIVE_DPI, &dpiX, &dpiY)) && dpiX != 0) info.dpi = dpiX;
        monitors.push_back(std::move(info));
    }
    std::sort(monitors.begin(), monitors.end(), [](const MonitorInfo& a, const MonitorInfo& b) {
        if (a.primary != b.primary) return a.primary;
        if (a.bounds.x != b.bounds.x) return a.bounds.x < b.bounds.x;
        return a.bounds.y < b.bounds.y;
    });
    int number = 0;
    for (MonitorInfo& info : monitors) {
        info.number = ++number;
        if (info.name.empty()) info.name = L"Экран " + std::to_wstring(info.number);
    }
    return monitors;
}

std::optional<MonitorInfo> findMonitor(HMONITOR handle) {
    for (MonitorInfo& info : enumerateMonitors()) {
        if (info.handle == handle) return std::move(info);
    }
    return std::nullopt;
}

std::optional<MonitorInfo> findMonitor(const std::wstring& device) {
    for (MonitorInfo& info : enumerateMonitors()) {
        if (::lstrcmpiW(info.device.c_str(), device.c_str()) == 0) return std::move(info);
    }
    return std::nullopt;
}

std::vector<MonitorArea> monitorAreas(const std::vector<MonitorInfo>& monitors) {
    std::vector<MonitorArea> areas;
    areas.reserve(monitors.size());
    for (const MonitorInfo& info : monitors) {
        areas.push_back(MonitorArea{toUtf8(info.device), info.bounds, info.work, info.dpi, info.primary});
    }
    return areas;
}

std::uint64_t monitorKey(const std::wstring& device) {
    std::uint64_t hash = 14'695'981'039'346'656'037ull;  // FNV-1a
    for (const wchar_t c : device) {
        hash ^= static_cast<std::uint16_t>(c);
        hash *= 1'099'511'628'211ull;
    }
    return hash != 0 ? hash : 1;
}

}  // namespace sk
