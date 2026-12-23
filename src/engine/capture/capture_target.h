#pragma once
#include <optional>
#include <string>

#include "../../core/privacy/masks.h"
#include "../platform/monitors.h"
#include "../platform/window_list.h"

namespace sk {

enum class TargetKind : std::uint8_t { None, Monitor, Window, Region };

// Выбор пользователя. Монитор задаётся именем устройства, а не HMONITOR: дескриптор меняется.
// Имя \\.\DISPLAY2 Windows может отдать другому дисплею, поэтому рядом хранится путь самого дисплея.
struct CaptureTarget {
    TargetKind kind = TargetKind::None;
    std::wstring monitorDevice;  // Monitor и Region
    std::wstring monitorId;      // путь дисплея на момент выбора; пусто, если Windows его не сообщила
    RectI region;                // Region: физические пиксели относительно угла монитора
    HWND window = nullptr;       // Window
    DWORD processId = 0;         // Window: защита от повторного использования HWND

    static CaptureTarget monitor(std::wstring device);
    static CaptureTarget regionOn(std::wstring device, RectI rect);
    static CaptureTarget ofWindow(HWND window);
    bool operator==(const CaptureTarget&) const = default;
};

enum class TargetStatus : std::uint8_t { Ready, Minimized, Gone };

// Текущее положение источника на рабочем столе. Проверяется перед каждым стартом:
// исчезнувший объект никогда не заменяется другим.
struct TargetState {
    TargetStatus status = TargetStatus::Gone;
    RectI desktop;          // физические границы содержимого на виртуальном рабочем столе
    GeometryKey geometry;
};
TargetState inspectTarget(const CaptureTarget& target);
// Монитор источника. nullopt — отключён или под его именем теперь другой дисплей.
std::optional<MonitorInfo> targetMonitor(const CaptureTarget& target);

VideoOrigin videoOrigin(const CaptureTarget& target);
ShotOrigin shotOrigin(const CaptureTarget& target, bool currentFrame);

}  // namespace sk
