#include "frame_strips.h"

#include <algorithm>

namespace sk {

FrameStrips frameStrips(const RectI& source, const RectI& bounds, const FrameMetrics& metrics, bool inside) {
    FrameStrips strips{};
    if (intersect(source, bounds).empty()) return strips;
    const int line = std::max(1, metrics.line);
    const int thick = std::max(line, metrics.corner);
    const int out = inside ? 0 : thick;
    // Внешний край рамки с каждой стороны; за bounds он не выходит.
    const int left = std::max(source.x - out, bounds.x), right = std::min(source.right() + out, bounds.right());
    const int top = std::max(source.y - out, bounds.y), bottom = std::min(source.bottom() + out, bounds.bottom());
    const int width = right - left, height = std::max(0, bottom - top - 2 * thick);

    // Линия — вплотную к краю источника, но всегда внутри своей полосы.
    const auto lineAt = [&](int edge, int from) { return std::clamp(edge, from, from + thick - line) - from; };
    const int topLine = lineAt(inside ? source.y : source.y - line, top);
    const int bottomLine = lineAt(inside ? source.bottom() - line : source.bottom(), bottom - thick);
    const int leftLine = lineAt(inside ? source.x : source.x - line, left);
    const int rightLine = lineAt(inside ? source.right() - line : source.right(), right - thick);

    // Плечи уголка короче у крошечной области, чтобы два угла не слились дальше середины.
    const int armX = std::clamp(metrics.arm, 0, width / 2);
    const int armY = std::clamp(std::min(metrics.arm, (bottom - top) / 2) - thick, 0, height / 2);

    const auto horizontal = [&](int y, int lineY) {
        FrameStrip strip;
        strip.window = {left, y, width, thick};
        strip.parts = {RectI{0, lineY, width, line}, RectI{0, 0, armX, thick}, RectI{width - armX, 0, armX, thick}};
        return strip;
    };
    const auto vertical = [&](int x, int lineX) {
        FrameStrip strip;
        if (height <= 0) return strip;
        strip.window = {x, top + thick, thick, height};
        strip.parts = {RectI{lineX, 0, line, height}, RectI{0, 0, thick, armY}, RectI{0, height - armY, thick, armY}};
        return strip;
    };
    strips = {horizontal(top, topLine), horizontal(bottom - thick, bottomLine), vertical(left, leftLine),
              vertical(right - thick, rightLine)};
    for (FrameStrip& strip : strips) {
        for (const RectI& part : strip.parts) {
            if (!part.empty() && !intersect(part.offset(strip.window.x, strip.window.y), source).empty())
                strip.overlaps = true;
        }
    }
    return strips;
}

RectI windowFrameBounds(const RectI& window, const RectI& monitor, const RectI& work) {
    return RectI::fromEdges(window.x >= work.x ? work.x : monitor.x, window.y >= work.y ? work.y : monitor.y,
                            window.right() <= work.right() ? work.right() : monitor.right(),
                            window.bottom() <= work.bottom() ? work.bottom() : monitor.bottom());
}

}  // namespace sk
