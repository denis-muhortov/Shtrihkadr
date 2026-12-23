#include "ink_gesture.h"

#include <algorithm>
#include <cmath>

namespace sk {
namespace {

constexpr RegionHandle kHandles[] = {
    RegionHandle::TopLeft, RegionHandle::TopRight, RegionHandle::BottomRight, RegionHandle::BottomLeft,
    RegionHandle::Top,     RegionHandle::Right,    RegionHandle::Bottom,      RegionHandle::Left};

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

bool inside(const RectF& box, PointF p) {
    return p.x >= box.x && p.y >= box.y && p.x <= box.right() && p.y <= box.bottom();
}

}  // namespace

PointF inkHandleCenter(const RectF& box, RegionHandle handle) {
    PointF c{box.x + box.w / 2, box.y + box.h / 2};
    if (movesLeft(handle)) c.x = box.x;
    if (movesRight(handle)) c.x = box.right();
    if (movesTop(handle)) c.y = box.y;
    if (movesBottom(handle)) c.y = box.bottom();
    return c;
}

RectF inkResized(const RectF& box, RegionHandle handle, float dx, float dy) {
    float left = box.x, top = box.y, right = box.right(), bottom = box.bottom();
    if (movesLeft(handle)) left += dx;
    if (movesRight(handle)) right += dx;
    if (movesTop(handle)) top += dy;
    if (movesBottom(handle)) bottom += dy;
    // Протянутый за противоположный край маркер не выворачивает объект в отрицательный размер.
    return {std::min(left, right), std::min(top, bottom), std::fabs(right - left), std::fabs(bottom - top)};
}

const InkShape* InkGesture::selectedShape() const {
    if (selected_ == 0) return nullptr;
    const auto& shapes = document_.shapes();
    const auto found = std::find_if(shapes.begin(), shapes.end(),
                                    [this](const InkShape& s) { return s.id == selected_; });
    return found == shapes.end() ? nullptr : &*found;
}

RegionHandle InkGesture::handleAt(PointF p, float radius) const {
    const InkShape* shape = selectedShape();
    if (!shape) return RegionHandle::None;
    const RectF box = shapeBounds(*shape);
    RegionHandle best = RegionHandle::None;
    float bestDistance = 0;
    for (const RegionHandle handle : kHandles) {
        const PointF c = inkHandleCenter(box, handle);
        if (std::fabs(p.x - c.x) > radius || std::fabs(p.y - c.y) > radius) continue;
        const float distance = std::hypot(p.x - c.x, p.y - c.y);
        if (best == RegionHandle::None || distance < bestDistance) {
            best = handle;
            bestDistance = distance;
        }
    }
    return best;
}

void InkGesture::validate() {
    if (!selectedShape()) selected_ = 0;
}

void InkGesture::press(InkTool tool, const InkStyle& style, PointF at, float reach) {
    release();  // потерянное отпускание кнопки завершает прежний жест
    start_ = last_ = at;
    reach_ = reach;
    switch (tool) {
    case InkTool::Pen:
    case InkTool::Marker:
    case InkTool::Line:
    case InkTool::Arrow:
    case InkTool::Rectangle:
    case InkTool::Ellipse:
        document_.begin(tool, style, at);
        mode_ = Mode::Draw;
        break;
    case InkTool::Select:
        pressSelect(at, reach);
        break;
    case InkTool::Eraser:
        mode_ = Mode::Erase;
        eraseAlong(at, at);
        break;
    case InkTool::Text:
    case InkTool::Cursor:
        break;
    }
}

void InkGesture::pressSelect(PointF at, float reach) {
    handle_ = handleAt(at, reach);
    Mode mode = Mode::Resize;
    if (handle_ == RegionHandle::None) {
        mode = Mode::Move;
        const InkShape* current = selectedShape();
        if (const auto hit = document_.hitTest(at, reach)) selected_ = *hit;
        // Середина контурной фигуры не попадание, но внутри рамки выделения объект тянут за неё.
        else if (!current || !inside(shapeBounds(*current), at)) selected_ = 0;
    }
    const InkShape* shape = selectedShape();
    if (!shape) return;
    before_ = shapeBounds(*shape);
    if (!document_.beginTransform(selected_)) return;
    revision_ = document_.revision();
    mode_ = mode;
}

void InkGesture::eraseAlong(PointF from, PointF to) {
    // Быстрое движение даёт редкие точки: промежутки проходим с шагом в радиус попадания.
    const float length = std::hypot(to.x - from.x, to.y - from.y);
    const int steps = std::clamp(static_cast<int>(length / std::max(1.0f, reach_)) + 1, 1, 256);
    for (int i = 1; i <= steps; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(steps);
        const PointF p{from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t};
        if (const auto hit = document_.hitTest(p, reach_)) {
            document_.erase(*hit);
            if (selected_ == *hit) selected_ = 0;
        }
    }
}

void InkGesture::move(PointF to, bool shift) {
    switch (mode_) {
    case Mode::Draw: document_.extend(to, shift); break;
    case Mode::Move: document_.moveBy(to.x - last_.x, to.y - last_.y); break;
    case Mode::Resize: document_.resizeTo(inkResized(before_, handle_, to.x - start_.x, to.y - start_.y)); break;
    case Mode::Erase: eraseAlong(last_, to); break;
    case Mode::Idle: break;
    }
    last_ = to;
}

void InkGesture::release() {
    if (mode_ == Mode::Draw) document_.commit();
    if (mode_ == Mode::Move || mode_ == Mode::Resize) document_.endTransform();
    mode_ = Mode::Idle;
}

void InkGesture::cancel() {
    if (mode_ == Mode::Draw) document_.cancel();
    if (mode_ == Mode::Move || mode_ == Mode::Resize) {
        document_.endTransform();
        if (document_.revision() != revision_) document_.undo();
    }
    mode_ = Mode::Idle;
}

void InkGesture::reset() {
    mode_ = Mode::Idle;
    selected_ = 0;
}

}  // namespace sk
