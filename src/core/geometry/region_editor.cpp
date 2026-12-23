#include "region_editor.h"

#include <cmath>
#include <cstdlib>

namespace sk {
namespace {

struct Ratio { int a = 0, b = 0; };

Ratio ratioOf(RegionAspect aspect) {
    switch (aspect) {
        case RegionAspect::Wide16x9: return {16, 9};
        case RegionAspect::Classic4x3: return {4, 3};
        case RegionAspect::Square: return {1, 1};
        case RegionAspect::Free: break;
    }
    return {};
}

int scaleRound(int value, int num, int den) {
    return static_cast<int>((std::int64_t{value} * num + den / 2) / den);
}
int scaleFloor(int value, int num, int den) {
    return static_cast<int>(std::int64_t{value} * num / den);
}

bool movesLeft(RegionHandle h) {
    return h == RegionHandle::TopLeft || h == RegionHandle::Left || h == RegionHandle::BottomLeft;
}
bool movesRight(RegionHandle h) {
    return h == RegionHandle::TopRight || h == RegionHandle::Right || h == RegionHandle::BottomRight;
}
bool movesTop(RegionHandle h) {
    return h == RegionHandle::TopLeft || h == RegionHandle::Top || h == RegionHandle::TopRight;
}
bool movesBottom(RegionHandle h) {
    return h == RegionHandle::BottomLeft || h == RegionHandle::Bottom || h == RegionHandle::BottomRight;
}

}  // namespace

RegionEditor::RegionEditor(SizeI bounds, std::optional<RectI> initial) : bounds_(bounds) {
    if (!initial) return;
    const RectI clipped = intersect(*initial, {0, 0, bounds_.w, bounds_.h});
    if (!clipped.empty()) rect_ = clipped;
}

bool RegionEditor::canConfirm() const { return rect_ && rect_->w >= kMinSide && rect_->h >= kMinSide; }

PointI RegionEditor::handleCenter(const RectI& r, RegionHandle h) {
    PointI c{r.x + r.w / 2, r.y + r.h / 2};
    if (movesLeft(h)) c.x = r.x;
    if (movesRight(h)) c.x = r.right();
    if (movesTop(h)) c.y = r.y;
    if (movesBottom(h)) c.y = r.bottom();
    return c;
}

RegionHandle RegionEditor::hitTest(PointI p, int handleRadius) const {
    if (!rect_) return RegionHandle::New;
    // Углы идут первыми: при равном расстоянии они полезнее сторон.
    static constexpr RegionHandle kHandles[] = {
        RegionHandle::TopLeft, RegionHandle::TopRight, RegionHandle::BottomRight, RegionHandle::BottomLeft,
        RegionHandle::Top,     RegionHandle::Right,    RegionHandle::Bottom,      RegionHandle::Left};
    const auto squared = [p](PointI c) {
        const std::int64_t dx = std::int64_t{p.x} - c.x, dy = std::int64_t{p.y} - c.y;
        return dx * dx + dy * dy;
    };
    RegionHandle best = RegionHandle::None;
    std::int64_t bestDistance = 0;
    for (const RegionHandle h : kHandles) {
        const PointI c = handleCenter(*rect_, h);
        if (std::abs(p.x - c.x) > handleRadius || std::abs(p.y - c.y) > handleRadius) continue;
        const std::int64_t distance = squared(c);
        if (best == RegionHandle::None || distance < bestDistance) {
            best = h;
            bestDistance = distance;
        }
    }
    const bool inside = rect_->contains(p);
    if (best == RegionHandle::None) return inside ? RegionHandle::Move : RegionHandle::New;
    // Крошечную рамку маркеры накрывают целиком: её середина остаётся захватом для переноса.
    if (inside && squared(handleCenter(*rect_, RegionHandle::Move)) < bestDistance) return RegionHandle::Move;
    return best;
}

void RegionEditor::beginDrag(PointI p, int handleRadius) {
    beforeDrag_ = rect_;
    active_ = hitTest(p, handleRadius);
    hitEdge_ = false;
    start_ = p;
    if (active_ == RegionHandle::New) {
        start_ = {std::clamp(p.x, 0, bounds_.w), std::clamp(p.y, 0, bounds_.h)};
        rect_.reset();
    }
}

void RegionEditor::dragTo(PointI p) {
    if (active_ == RegionHandle::None) return;
    hitEdge_ = false;
    if (active_ == RegionHandle::Move) {
        const RectI from = *beforeDrag_;
        const int wantX = from.x + (p.x - start_.x), wantY = from.y + (p.y - start_.y);
        const int x = std::clamp(wantX, 0, bounds_.w - from.w);
        const int y = std::clamp(wantY, 0, bounds_.h - from.h);
        hitEdge_ = x != wantX || y != wantY;
        rect_ = RectI{x, y, from.w, from.h};
        return;
    }
    if (active_ == RegionHandle::New) {
        rect_ = applyAspect(start_, p, active_);
    } else {
        const RectI from = *beforeDrag_;
        // Точка захвата внутри маркера сохраняется, чтобы край не прыгал под курсор.
        const PointI grab = handleCenter(from, active_);
        const PointI moving{p.x + (grab.x - start_.x), p.y + (grab.y - start_.y)};
        PointI anchor{movesLeft(active_) ? from.right() : from.x, movesTop(active_) ? from.bottom() : from.y};
        PointI target = moving;
        if (!movesLeft(active_) && !movesRight(active_)) {
            anchor.x = from.x;
            target.x = from.right();
        }
        if (!movesTop(active_) && !movesBottom(active_)) {
            anchor.y = from.y;
            target.y = from.bottom();
        }
        rect_ = applyAspect(anchor, target, active_);
    }
    const PointI clamped{std::clamp(p.x, 0, bounds_.w), std::clamp(p.y, 0, bounds_.h)};
    if (clamped != p) hitEdge_ = true;
}

RectI RegionEditor::applyAspect(PointI anchor, PointI p, RegionHandle h) {
    const PointI q{std::clamp(p.x, 0, bounds_.w), std::clamp(p.y, 0, bounds_.h)};
    const Ratio ratio = ratioOf(aspect_);
    if (ratio.a == 0) return fromPoints(anchor, q);

    const bool corner = h == RegionHandle::New || ((movesLeft(h) || movesRight(h)) && (movesTop(h) || movesBottom(h)));
    const bool horizontal = movesLeft(h) || movesRight(h);
    const bool leftward = p.x < anchor.x, upward = p.y < anchor.y;
    const int roomW = leftward ? anchor.x : bounds_.w - anchor.x;
    const int roomH = upward ? anchor.y : bounds_.h - anchor.y;
    int w = std::abs(p.x - anchor.x), ht = std::abs(p.y - anchor.y);

    if (corner) {
        const bool byWidth = std::int64_t{w} * ratio.b >= std::int64_t{ht} * ratio.a;
        if (!byWidth) w = scaleRound(ht, ratio.a, ratio.b);
        const int limit = std::min(roomW, scaleFloor(roomH, ratio.a, ratio.b));
        if (w > limit) hitEdge_ = true;
        w = std::min(w, limit);
        ht = scaleRound(w, ratio.b, ratio.a);
        return {leftward ? anchor.x - w : anchor.x, upward ? anchor.y - ht : anchor.y, w, ht};
    }
    // Боковой маркер: вторая сторона растёт от середины прежней рамки.
    const RectI from = *beforeDrag_;
    if (horizontal) {
        const int limit = std::min(roomW, scaleFloor(bounds_.h, ratio.a, ratio.b));
        if (w > limit) hitEdge_ = true;
        w = std::min(w, limit);
        ht = scaleRound(w, ratio.b, ratio.a);
        const int y = std::clamp(from.y + (from.h - ht) / 2, 0, bounds_.h - ht);
        return {leftward ? anchor.x - w : anchor.x, y, w, ht};
    }
    const int limit = std::min(roomH, scaleFloor(bounds_.w, ratio.b, ratio.a));
    if (ht > limit) hitEdge_ = true;
    ht = std::min(ht, limit);
    w = std::min(scaleRound(ht, ratio.a, ratio.b), bounds_.w);
    const int x = std::clamp(from.x + (from.w - w) / 2, 0, bounds_.w - w);
    return {x, upward ? anchor.y - ht : anchor.y, w, ht};
}

void RegionEditor::endDrag() {
    if (active_ == RegionHandle::None) return;
    active_ = RegionHandle::None;
    if (rect_ && rect_->empty()) rect_.reset();
}

void RegionEditor::cancelDrag() {
    if (active_ == RegionHandle::None) return;
    active_ = RegionHandle::None;
    rect_ = beforeDrag_;
    hitEdge_ = false;
}

void RegionEditor::nudge(int dx, int dy) {
    hitEdge_ = false;
    if (!rect_) return;
    const int wantX = rect_->x + dx, wantY = rect_->y + dy;
    rect_->x = std::clamp(wantX, 0, bounds_.w - rect_->w);
    rect_->y = std::clamp(wantY, 0, bounds_.h - rect_->h);
    hitEdge_ = rect_->x != wantX || rect_->y != wantY;
}

bool RegionEditor::setSize(SizeI size) {
    if (size.empty() || size.w > bounds_.w || size.h > bounds_.h) return false;
    const int wantX = rect_ ? rect_->x : (bounds_.w - size.w) / 2;
    const int wantY = rect_ ? rect_->y : (bounds_.h - size.h) / 2;
    const int x = std::min(wantX, bounds_.w - size.w), y = std::min(wantY, bounds_.h - size.h);
    hitEdge_ = x != wantX || y != wantY;
    rect_ = RectI{x, y, size.w, size.h};
    return true;
}

void RegionEditor::setAspect(RegionAspect aspect) {
    aspect_ = aspect;
    hitEdge_ = false;
    const Ratio ratio = ratioOf(aspect);
    if (ratio.a == 0 || !rect_) return;
    int w = rect_->w;
    int h = scaleRound(w, ratio.b, ratio.a);
    if (w > bounds_.w || h > bounds_.h) {
        w = std::min(bounds_.w, scaleFloor(bounds_.h, ratio.a, ratio.b));
        h = scaleRound(w, ratio.b, ratio.a);
        hitEdge_ = true;
    }
    const int wantX = rect_->x + (rect_->w - w) / 2, wantY = rect_->y + (rect_->h - h) / 2;
    const int x = std::clamp(wantX, 0, bounds_.w - w), y = std::clamp(wantY, 0, bounds_.h - h);
    hitEdge_ = hitEdge_ || x != wantX || y != wantY;
    rect_ = RectI{x, y, w, h};
}

}  // namespace sk
