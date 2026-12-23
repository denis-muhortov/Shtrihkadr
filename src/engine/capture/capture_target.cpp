// Выбранный источник и его текущее положение. Исчезнувший объект никогда не заменяется другим.
#include "capture_target.h"

#include <utility>

namespace sk {
namespace {

bool sameWindow(const CaptureTarget& target) {
    if (target.window == nullptr || !::IsWindow(target.window)) return false;
    DWORD processId = 0;
    ::GetWindowThreadProcessId(target.window, &processId);
    return processId == target.processId;
}

// Участок монитора, который реально записывается, в координатах монитора.
RectI partOnMonitor(const CaptureTarget& target, const MonitorInfo& monitor) {
    const RectI whole{0, 0, monitor.bounds.w, monitor.bounds.h};
    return target.kind == TargetKind::Region ? intersect(target.region, whole) : whole;
}

TargetState inspectWindow(const CaptureTarget& target) {
    TargetState state;
    if (!sameWindow(target)) return state;
    // Скрытое окно не рисуется так же, как свёрнутое: ждём возвращения того же самого.
    if (::IsIconic(target.window) || !::IsWindowVisible(target.window)) {
        state.status = TargetStatus::Minimized;
        return state;
    }
    const RectI frame = windowFrame(target.window);
    if (frame.empty()) return state;
    state.status = TargetStatus::Ready;
    state.desktop = frame;
    state.geometry = {frame.size(), windowDpi(target.window), Rotation::Deg0};
    return state;
}

}  // namespace

CaptureTarget CaptureTarget::monitor(std::wstring device) {
    CaptureTarget target;
    target.kind = TargetKind::Monitor;
    target.monitorDevice = std::move(device);
    return target;
}

CaptureTarget CaptureTarget::regionOn(std::wstring device, RectI rect) {
    CaptureTarget target;
    target.kind = TargetKind::Region;
    target.monitorDevice = std::move(device);
    target.region = rect;
    return target;
}

CaptureTarget CaptureTarget::ofWindow(HWND window) {
    CaptureTarget target;
    target.kind = TargetKind::Window;
    target.window = window;
    ::GetWindowThreadProcessId(window, &target.processId);
    return target;
}

TargetState inspectTarget(const CaptureTarget& target) {
    if (target.kind == TargetKind::Window) return inspectWindow(target);
    TargetState state;
    if (target.kind == TargetKind::None) return state;
    const auto monitor = findMonitor(target.monitorDevice);
    if (!monitor) return state;
    const RectI part = partOnMonitor(target, *monitor);
    if (part.empty()) return state;
    state.status = TargetStatus::Ready;
    state.desktop = part.offset(monitor->bounds.x, monitor->bounds.y);
    state.geometry = {part.size(), monitor->dpi, monitor->rotation};
    return state;
}

VideoOrigin videoOrigin(const CaptureTarget& target) {
    VideoOrigin origin;
    if (target.kind == TargetKind::None) return origin;
    if (target.kind == TargetKind::Window) {
        origin.kind = VideoOrigin::Kind::Window;
        return origin;
    }
    origin.kind = target.kind == TargetKind::Region ? VideoOrigin::Kind::Region : VideoOrigin::Kind::Monitor;
    origin.monitor = monitorKey(target.monitorDevice);
    if (const auto monitor = findMonitor(target.monitorDevice)) {
        origin.onMonitor = partOnMonitor(target, *monitor);
        origin.current = {origin.onMonitor.size(), monitor->dpi, monitor->rotation};
    } else if (target.kind == TargetKind::Region) {
        origin.onMonitor = target.region;
    }
    return origin;
}

ShotOrigin shotOrigin(const CaptureTarget& target, bool currentFrame) {
    ShotOrigin origin;
    if (currentFrame || target.kind == TargetKind::None) return origin;
    if (target.kind == TargetKind::Window) {
        origin.kind = ShotOrigin::Kind::Window;
        return origin;
    }
    const VideoOrigin place = videoOrigin(target);
    origin.kind = target.kind == TargetKind::Region ? ShotOrigin::Kind::Region : ShotOrigin::Kind::Monitor;
    origin.monitor = place.monitor;
    origin.onMonitor = place.onMonitor;
    return origin;
}

}  // namespace sk
