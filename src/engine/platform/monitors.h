#pragma once
#include <optional>
#include <string>
#include <vector>

#include "../../core/ui/panel_layout.h"
#include "win.h"

namespace sk {

struct MonitorInfo {
    HMONITOR handle = nullptr;
    int number = 0;              // номер для пользователя, начиная с 1; основной дисплей всегда первый
    std::wstring device;         // \\.\DISPLAY1
    std::wstring name;           // понятное имя модели либо «Экран N»
    std::vector<std::wstring> ids;  // пути подключённых дисплеев; несколько при дублировании, пусто — неизвестно
    RectI bounds;                // физические пиксели виртуального рабочего стола
    RectI work;
    unsigned dpi = 96;
    Rotation rotation = Rotation::Deg0;
    bool primary = false;
};

std::vector<MonitorInfo> enumerateMonitors();
std::optional<MonitorInfo> findMonitor(HMONITOR handle);
std::optional<MonitorInfo> findMonitor(const std::wstring& device);
std::vector<MonitorArea> monitorAreas(const std::vector<MonitorInfo>& monitors);

// Устойчивый в пределах сеанса идентификатор для правил масок (хеш имени устройства, не 0).
std::uint64_t monitorKey(const std::wstring& device);

}  // namespace sk
