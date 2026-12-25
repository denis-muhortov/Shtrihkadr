#include "tip_place.h"

#include <algorithm>

namespace sk {

RectI placeTip(const RectI& element, const RectI& avoid, SizeI tip, const RectI& work, int gap) {
    // Прижим к рабочей области; не влезающее целиком встаёт по левому и верхнему краю.
    const auto fitX = [&](int x) { return std::max(work.x, std::min(x, work.right() - tip.w)); };
    const auto fitY = [&](int y) { return std::max(work.y, std::min(y, work.bottom() - tip.h)); };
    const int x = fitX(element.x + (element.w - tip.w) / 2);
    for (const RectI& area : {avoid, element}) {
        if (const int y = area.y - gap - tip.h; y >= work.y) return {x, fitY(y), tip.w, tip.h};
        if (const int y = area.bottom() + gap; y + tip.h <= work.bottom()) return {x, fitY(y), tip.w, tip.h};
    }
    const int y = fitY(element.y + (element.h - tip.h) / 2);
    if (element.right() + gap + tip.w <= work.right()) return {element.right() + gap, y, tip.w, tip.h};
    if (element.x - gap - tip.w >= work.x) return {element.x - gap - tip.w, y, tip.w, tip.h};
    return {x, fitY(element.y - gap - tip.h), tip.w, tip.h};
}

std::optional<RectI> placeTipBeside(const RectI& row, const RectI& card, SizeI tip, const RectI& work, int gap) {
    const int y = std::max(work.y, std::min(row.y + (row.h - tip.h) / 2, work.bottom() - tip.h));
    if (const int x = card.right() + gap; x + tip.w <= work.right()) return RectI{x, y, tip.w, tip.h};
    if (const int x = card.x - gap - tip.w; x >= work.x) return RectI{x, y, tip.w, tip.h};
    return std::nullopt;
}

}  // namespace sk
