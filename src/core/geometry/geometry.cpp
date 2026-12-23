#include "geometry.h"

#include <cmath>

namespace sk {
namespace {

std::int64_t divRound(std::int64_t num, std::int64_t den) { return (num + den / 2) / den; }

// Вписать source в box с сохранением пропорций, не увеличивая. Стороны не меньше 1.
SizeI shrinkToFit(SizeI source, SizeI box) {
    if (source.w <= box.w && source.h <= box.h) return source;
    const std::int64_t sw = source.w, sh = source.h;
    if (sw * box.h >= sh * box.w) {
        return {box.w, std::max(1, static_cast<int>(divRound(sh * box.w, sw)))};
    }
    return {std::max(1, static_cast<int>(divRound(sw * box.h, sh))), box.h};
}

}  // namespace

RectI intersect(const RectI& a, const RectI& b) {
    if (a.empty() || b.empty()) return {};
    // Правые края считаются в 64 битах: чужой огромный прямоугольник не должен переполнить int.
    const std::int64_t l = std::max(a.x, b.x);
    const std::int64_t t = std::max(a.y, b.y);
    const std::int64_t r = std::min(std::int64_t{a.x} + a.w, std::int64_t{b.x} + b.w);
    const std::int64_t btm = std::min(std::int64_t{a.y} + a.h, std::int64_t{b.y} + b.h);
    if (r <= l || btm <= t) return {};
    return {static_cast<int>(l), static_cast<int>(t), static_cast<int>(r - l), static_cast<int>(btm - t)};
}

RectI fromPoints(PointI a, PointI b) {
    return RectI::fromEdges(std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x), std::max(a.y, b.y));
}

OutputLayout computeOutput(SizeI source, SizeProfile profile) {
    if (source.empty()) return {};
    SizeI content = source;
    if (profile == SizeProfile::Fit1080) {
        const SizeI box = source.h > source.w ? SizeI{1080, 1920} : SizeI{1920, 1080};
        content = shrinkToFit(source, box);
    }
    const SizeI frame{content.w + content.w % 2, content.h + content.h % 2};
    return {frame, {0, 0, content.w, content.h}};
}

RectI fitInside(SizeI source, SizeI frame) {
    if (source.empty() || frame.empty()) return {};
    const SizeI size = shrinkToFit(source, frame);
    return {(frame.w - size.w) / 2, (frame.h - size.h) / 2, size.w, size.h};
}

int toPhysical(double logical, unsigned dpi) {
    return static_cast<int>(std::lround(logical * static_cast<double>(dpi ? dpi : 96u) / 96.0));
}

double toLogical(int physical, unsigned dpi) {
    return static_cast<double>(physical) * 96.0 / static_cast<double>(dpi ? dpi : 96u);
}

}  // namespace sk
