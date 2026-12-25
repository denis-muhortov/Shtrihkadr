#include "panel_layout.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <utility>

namespace sk {
namespace {

SizeI physicalSize(SizeI logical, unsigned dpi) { return {toPhysical(logical.w, dpi), toPhysical(logical.h, dpi)}; }

// Уменьшает то, что не помещается, и сдвигает внутрь рабочей области.
RectI fitIn(const RectI& work, RectI rect) {
    rect.w = std::clamp(rect.w, 0, std::max(0, work.w));
    rect.h = std::clamp(rect.h, 0, std::max(0, work.h));
    rect.x = std::clamp(rect.x, work.x, work.x + std::max(0, work.w) - rect.w);
    rect.y = std::clamp(rect.y, work.y, work.y + std::max(0, work.h) - rect.h);
    return rect;
}

void dock(RectI& rect, const RectI& work, DockEdge edge, int margin) {
    switch (edge) {
        case DockEdge::Top: rect.y = work.y + margin; break;
        case DockEdge::Bottom: rect.y = work.bottom() - margin - rect.h; break;
        case DockEdge::Left: rect.x = work.x + margin; break;
        case DockEdge::Right: rect.x = work.right() - margin - rect.w; break;
        case DockEdge::None: break;
    }
}

std::int64_t distanceSquared(const RectI& r, PointI p) {
    const std::int64_t dx = std::max({r.x - p.x, p.x - (r.right() - 1), 0});
    const std::int64_t dy = std::max({r.y - p.y, p.y - (r.bottom() - 1), 0});
    return dx * dx + dy * dy;
}

const MonitorArea* monitorOf(const std::vector<MonitorArea>& monitors, const RectI& rect) {
    return monitorAt(monitors, {rect.x + rect.w / 2, rect.y + rect.h / 2});
}

}  // namespace

const MonitorArea* monitorAt(const std::vector<MonitorArea>& monitors, PointI p) {
    const MonitorArea* best = nullptr;
    std::int64_t bestDistance = std::numeric_limits<std::int64_t>::max();
    for (const MonitorArea& m : monitors) {
        const std::int64_t distance = distanceSquared(m.bounds, p);
        if (distance < bestDistance) {
            best = &m;
            bestDistance = distance;
        }
    }
    return best;
}

const MonitorArea* primaryMonitor(const std::vector<MonitorArea>& monitors) {
    for (const MonitorArea& m : monitors) {
        if (m.primary) return &m;
    }
    return monitors.empty() ? nullptr : &monitors.front();
}

RectI defaultPanelRect(const MonitorArea& monitor, SizeI logicalSize) {
    const SizeI size = physicalSize(logicalSize, monitor.dpi);
    const RectI& work = monitor.work;
    const int x = work.x + (work.w - size.w) / 2;
    const int y = work.y + toPhysical(kPanelMargin, monitor.dpi);
    return fitIn(work, {x, y, size.w, size.h});
}

RectI restorePanelRect(const std::vector<MonitorArea>& monitors, const PanelPlacement& placement, SizeI logicalSize) {
    const MonitorArea* monitor = primaryMonitor(monitors);
    if (!monitor) return {};
    if (!placement.known) return defaultPanelRect(*monitor, logicalSize);
    for (const MonitorArea& m : monitors) {
        if (m.id == placement.monitor) monitor = &m;
    }
    const SizeI size = physicalSize(logicalSize, monitor->dpi);
    RectI rect{monitor->work.x + toPhysical(placement.x, monitor->dpi),
               monitor->work.y + toPhysical(placement.y, monitor->dpi), size.w, size.h};
    dock(rect, monitor->work, placement.edge, toPhysical(kPanelMargin, monitor->dpi));
    return fitIn(monitor->work, rect);
}

// Свёрнутость панели здесь неизвестна: compact сохраняет вызывающий.
PanelPlacement settlePanel(const std::vector<MonitorArea>& monitors, RectI& rect) {
    PanelPlacement placement;
    const MonitorArea* monitor = monitorOf(monitors, rect);
    if (!monitor) return placement;
    const RectI& work = monitor->work;
    // Только размер: положение за краем нужно ниже для прилипания.
    rect.w = std::clamp(rect.w, 0, std::max(0, work.w));
    rect.h = std::clamp(rect.h, 0, std::max(0, work.h));

    const int snap = toPhysical(kSnapDistance, monitor->dpi);
    const int margin = toPhysical(kPanelMargin, monitor->dpi);
    struct Side {
        DockEdge edge;
        int distance;
        bool vertical;
    };
    // Вытянутая за край панель считается прижатой к нему: расстояние ноль.
    const Side sides[] = {{DockEdge::Top, std::max(0, rect.y - work.y), true},
                          {DockEdge::Bottom, std::max(0, work.bottom() - rect.bottom()), true},
                          {DockEdge::Left, std::max(0, rect.x - work.x), false},
                          {DockEdge::Right, std::max(0, work.right() - rect.right()), false}};
    placement.edge = DockEdge::None;
    int nearest = snap + 1;
    bool snappedVertical = false, snappedHorizontal = false;
    // Из противоположных краёв берётся ближний: в узкой области подходят оба.
    const auto closer = [&sides](int i) { return sides[i].distance <= sides[i ^ 1].distance; };
    for (int i = 0; i < 4; ++i) {
        const Side& side = sides[i];
        bool& snapped = side.vertical ? snappedVertical : snappedHorizontal;
        if (side.distance > snap || snapped || !closer(i)) continue;
        snapped = true;
        dock(rect, work, side.edge, margin);
        if (side.distance < nearest) {
            nearest = side.distance;
            placement.edge = side.edge;
        }
    }
    rect = fitIn(work, rect);

    placement.known = true;
    placement.monitor = monitor->id;
    placement.x = static_cast<int>(std::lround(toLogical(rect.x - work.x, monitor->dpi)));
    placement.y = static_cast<int>(std::lround(toLogical(rect.y - work.y, monitor->dpi)));
    return placement;
}

RectI keepVisible(const std::vector<MonitorArea>& monitors, RectI rect) {
    const MonitorArea* monitor = monitorOf(monitors, rect);
    return monitor ? fitIn(monitor->work, rect) : rect;
}

DockEdge nearestEdge(const MonitorArea& monitor, const RectI& rect) {
    const RectI& work = monitor.work;
    const std::pair<DockEdge, int> sides[] = {{DockEdge::Top, rect.y - work.y},
                                              {DockEdge::Bottom, work.bottom() - rect.bottom()},
                                              {DockEdge::Left, rect.x - work.x},
                                              {DockEdge::Right, work.right() - rect.right()}};
    auto best = sides[0];
    for (const auto& side : sides) {
        if (std::max(0, side.second) < std::max(0, best.second)) best = side;
    }
    return best.first;
}

RectI tabRect(const MonitorArea& monitor, const RectI& near, SizeI tabLogical, DockEdge edge) {
    const RectI& work = monitor.work;
    const SizeI size = physicalSize(tabLogical, monitor.dpi);
    RectI rect{near.x + (near.w - size.w) / 2, near.y + (near.h - size.h) / 2, size.w, size.h};
    // Вдоль края язычок не заходит в угол: там кнопки развёрнутых окон.
    const int margin = toPhysical(kPanelMargin, monitor.dpi);
    if (edge == DockEdge::Left || edge == DockEdge::Right)
        rect.y = std::clamp(rect.y, work.y + margin, std::max(work.y + margin, work.bottom() - margin - rect.h));
    else
        rect.x = std::clamp(rect.x, work.x + margin, std::max(work.x + margin, work.right() - margin - rect.w));
    dock(rect, work, edge, 0);
    return fitIn(work, rect);
}

RectI panelFromTab(const MonitorArea& monitor, const RectI& tab, SizeI panelLogical, DockEdge edge) {
    const SizeI size = physicalSize(panelLogical, monitor.dpi);
    RectI rect{tab.x + (tab.w - size.w) / 2, tab.y + (tab.h - size.h) / 2, size.w, size.h};
    dock(rect, monitor.work, edge, toPhysical(kPanelMargin, monitor.dpi));
    return fitIn(monitor.work, rect);
}

RectI placeCard(const MonitorArea& monitor, const RectI& panel, SizeI cardPhysical, int alignX, int gapPhysical) {
    const RectI& work = monitor.work;
    const int below = work.bottom() - panel.bottom() - gapPhysical;
    const int above = panel.y - work.y - gapPhysical;
    const bool down = below >= above;
    const int space = down ? below : above;
    // Высокую карточку укорачиваем, чтобы она не закрыла панель с кнопкой «Стоп».
    const int height = space > 0 ? std::min(cardPhysical.h, space) : cardPhysical.h;
    const int y = down ? panel.bottom() + gapPhysical : panel.y - gapPhysical - height;
    return fitIn(work, {alignX, y, cardPhysical.w, height});
}

}  // namespace sk
