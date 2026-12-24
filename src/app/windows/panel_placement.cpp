#include "pch.h"
#include "panel_placement.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "../../engine/platform/monitors.h"
#include "../model/app_controller.h"

namespace sk {
namespace {

constexpr double kResizeMs = 160;

std::vector<MonitorArea> areas() { return monitorAreas(enumerateMonitors()); }

PointI centre(const RectI& r) { return {r.x + r.w / 2, r.y + r.h / 2}; }

void remember(const PanelPlacement& placement) {
    app().updateSettings([&placement](Settings& settings) {
        if (!settings.general.rememberPosition) return;
        const bool compact = settings.panel.compact;
        settings.panel = placement;
        settings.panel.compact = compact;
    });
}

}  // namespace

PanelPlacer::PanelPlacer(FloatingWindow& host) : host_(host) {
    timer_ = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread().CreateTimer();
    timer_.Interval(std::chrono::milliseconds(15));
    timer_.Tick(life_.wrap([this](auto&&, auto&&) { step(); }));
}

PanelPlacer::~PanelPlacer() {
    life_.end();
    timer_.Stop();
}

void PanelPlacer::moveTo(const RectI& card) {
    timer_.Stop();
    target_ = card;
    host_.place(card);
}

void PanelPlacer::placeInitial(SizeI logical) {
    const auto monitors = areas();
    const Settings& settings = app().settings();
    PanelPlacement saved = settings.panel;
    if (!settings.general.rememberPosition) saved.known = false;
    const RectI rect = restorePanelRect(monitors, saved, logical);
    if (rect.empty()) return;
    moveTo(rect);
    // Перенос на монитор с другим масштабом меняет поле тени: ставим повторно уже с его DPI.
    host_.place(rect);
}

void PanelPlacer::resize(SizeI logical, bool animate) {
    if (dragging_) return;
    const unsigned dpi = host_.dpi();
    const SizeI size{toPhysical(logical.w, dpi), toPhysical(logical.h, dpi)};
    const RectI from = target_.empty() ? host_.card() : target_;
    // Уже стоит или едет туда: повторный вызов не обрывает анимацию.
    if (size == from.size() && (timer_.IsRunning() || host_.card() == from)) return;

    const auto monitors = areas();
    const MonitorArea* area = monitorAt(monitors, centre(from));
    RectI to{from.x, from.y, size.w, size.h};
    if (area) {
        const int edgeZone = toPhysical(kPanelMargin + kSnapDistance, dpi);
        const PointI middle = centre(from);
        // Панель растёт от того, у чего стоит: от середины экрана, правого или нижнего края.
        if (std::abs(middle.x - (area->work.x + area->work.w / 2)) <= toPhysical(48, dpi)) to.x = middle.x - size.w / 2;
        else if (area->work.right() - from.right() <= edgeZone) to.x = from.right() - size.w;
        if (area->work.bottom() - from.bottom() <= edgeZone) to.y = from.bottom() - size.h;
    }
    to = keepVisible(monitors, to);

    if (!animate || !host_.visible() || app().state().reducedMotion) {
        moveTo(to);
        return;
    }
    from_ = host_.card();
    target_ = to;
    started_ = GetTickCount64();
    timer_.Start();
}

void PanelPlacer::step() {
    const double t = std::min(1.0, static_cast<double>(GetTickCount64() - started_) / kResizeMs);
    const double eased = 1 - std::pow(1 - t, 3);
    const auto mix = [eased](int a, int b) { return a + static_cast<int>(std::lround((b - a) * eased)); };
    host_.place({mix(from_.x, target_.x), mix(from_.y, target_.y), mix(from_.w, target_.w), mix(from_.h, target_.h)});
    if (t >= 1) timer_.Stop();
}

void PanelPlacer::displayChanged() {
    const auto monitors = areas();
    if (monitors.empty() || target_.empty()) return;
    const PointI middle = centre(target_);
    const bool onScreen = std::any_of(monitors.begin(), monitors.end(),
                                      [&](const MonitorArea& m) { return m.bounds.contains(middle); });
    if (onScreen) {
        moveTo(keepVisible(monitors, target_));
        return;
    }
    // Монитор отключили: панель возвращается в видимую часть основного экрана.
    const MonitorArea* primary = primaryMonitor(monitors);
    if (!primary) return;
    const unsigned dpi = host_.dpi();
    const SizeI logical{static_cast<int>(std::lround(toLogical(target_.w, dpi))),
                        static_cast<int>(std::lround(toLogical(target_.h, dpi)))};
    moveTo(defaultPanelRect(*primary, logical));
}

void PanelPlacer::beginDrag() {
    timer_.Stop();
    if (!GetCursorPos(&grab_)) return;
    grabbed_ = target_.empty() ? host_.card() : target_;
    host_.place(grabbed_);
    dragging_ = true;
    moved_ = false;
}

void PanelPlacer::drag() {
    if (!dragging_) return;
    POINT cursor{};
    if (!GetCursorPos(&cursor)) return;
    const int dx = cursor.x - grab_.x, dy = cursor.y - grab_.y;
    // Порог отличает перенос от щелчка и двойного щелчка по ручке.
    if (!moved_ && std::abs(dx) < GetSystemMetrics(SM_CXDRAG) && std::abs(dy) < GetSystemMetrics(SM_CYDRAG)) return;
    moved_ = true;
    target_ = grabbed_.offset(dx, dy);
    host_.place(target_);
}

bool PanelPlacer::endDrag() {
    if (!dragging_) return false;
    dragging_ = false;
    if (!moved_) return false;
    RectI rect = target_;
    const PanelPlacement placement = settlePanel(areas(), rect);
    moveTo(rect);
    if (placement.known) remember(placement);
    return true;
}

void PanelPlacer::nudge(int dx, int dy) {
    if (dragging_) return;
    const unsigned dpi = host_.dpi();
    const RectI from = target_.empty() ? host_.card() : target_;
    const auto monitors = areas();
    const RectI to = keepVisible(monitors, from.offset(toPhysical(dx, dpi), toPhysical(dy, dpi)));
    moveTo(to);
    // Без прилипания: шаг 8 пикселей иначе никогда не увёл бы панель от края.
    const MonitorArea* area = monitorAt(monitors, centre(to));
    if (!area) return;
    PanelPlacement placement;
    placement.known = true;
    placement.monitor = area->id;
    placement.x = static_cast<int>(std::lround(toLogical(to.x - area->work.x, area->dpi)));
    placement.y = static_cast<int>(std::lround(toLogical(to.y - area->work.y, area->dpi)));
    placement.edge = DockEdge::None;
    remember(placement);
}

}  // namespace sk
