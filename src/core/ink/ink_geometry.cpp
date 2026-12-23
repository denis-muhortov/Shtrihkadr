// Геометрия объектов разметки: границы, попадание, стрелка, Shift и сглаживание.
#include "ink_model.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace sk {
namespace {

constexpr float kMinStep = 1.5f;                                  // физические пиксели между узлами кривой
constexpr float kHeadAngle = std::numbers::pi_v<float> * 28 / 180;  // раскрытие наконечника

float distance(PointF a, PointF b) { return std::hypot(b.x - a.x, b.y - a.y); }

float segmentDistance(PointF p, PointF a, PointF b) {
    const float dx = b.x - a.x, dy = b.y - a.y;
    const float squared = dx * dx + dy * dy;
    float t = squared > 0 ? ((p.x - a.x) * dx + (p.y - a.y) * dy) / squared : 0.0f;
    t = std::clamp(t, 0.0f, 1.0f);
    return distance(p, {a.x + dx * t, a.y + dy * t});
}

bool insideEllipse(PointF p, PointF centre, float rx, float ry) {
    if (rx <= 0 || ry <= 0) return false;
    const float x = (p.x - centre.x) / rx, y = (p.y - centre.y) / ry;
    return x * x + y * y <= 1.0f;
}

bool insideBox(PointF p, float l, float t, float r, float b) { return p.x >= l && p.x <= r && p.y >= t && p.y <= b; }

}  // namespace

ArrowHead arrowHead(PointF from, PointF to, float width) {
    const float length = distance(from, to);
    if (length <= 0) return {to, to};
    // Наконечник растёт с толщиной, но не длиннее самой стрелки.
    const float head = std::min(length, std::max(12.0f, width * 4));
    const float back = std::atan2(from.y - to.y, from.x - to.x);
    return {{to.x + head * std::cos(back + kHeadAngle), to.y + head * std::sin(back + kHeadAngle)},
            {to.x + head * std::cos(back - kHeadAngle), to.y + head * std::sin(back - kHeadAngle)}};
}

RectF shapeBounds(const InkShape& shape) {
    if (shape.points.empty()) return {};
    const PointF first = shape.points[0];
    if (shape.tool == InkTool::Text) {
        // До измерения отрисовщиком размер оценивается по кеглю.
        const float w = shape.textSize.empty() ? shape.style.fontSize * 0.6f * static_cast<float>(shape.text.size())
                                               : static_cast<float>(shape.textSize.w);
        const float h = shape.textSize.empty() ? shape.style.fontSize * 1.25f : static_cast<float>(shape.textSize.h);
        return {first.x, first.y, w, h};
    }
    float left = first.x, top = first.y, right = first.x, bottom = first.y;
    const auto include = [&](PointF p) {
        left = std::min(left, p.x);
        top = std::min(top, p.y);
        right = std::max(right, p.x);
        bottom = std::max(bottom, p.y);
    };
    for (const PointF& p : shape.points) include(p);
    if (shape.tool == InkTool::Arrow && shape.points.size() == 2) {
        const ArrowHead head = arrowHead(first, shape.points[1], shape.style.width);
        include(head.left);
        include(head.right);
    }
    const float half = shape.style.width / 2;
    return {left - half, top - half, right - left + shape.style.width, bottom - top + shape.style.width};
}

bool hitShape(const InkShape& shape, PointF p, float tolerance) {
    if (shape.points.empty()) return false;
    const PointF a = shape.points.front(), b = shape.points.back();
    const float reach = shape.style.width / 2 + tolerance;
    switch (shape.tool) {
        case InkTool::Pen:
        case InkTool::Marker:
            if (shape.points.size() == 1) return distance(p, a) <= reach;
            for (std::size_t i = 1; i < shape.points.size(); ++i) {
                if (segmentDistance(p, shape.points[i - 1], shape.points[i]) <= reach) return true;
            }
            return false;
        case InkTool::Line:
            return segmentDistance(p, a, b) <= reach;
        case InkTool::Arrow: {
            const ArrowHead head = arrowHead(a, b, shape.style.width);
            return segmentDistance(p, a, b) <= reach || segmentDistance(p, b, head.left) <= reach ||
                   segmentDistance(p, b, head.right) <= reach;
        }
        case InkTool::Rectangle: {
            const float l = std::min(a.x, b.x), t = std::min(a.y, b.y);
            const float r = std::max(a.x, b.x), btm = std::max(a.y, b.y);
            if (!insideBox(p, l - reach, t - reach, r + reach, btm + reach)) return false;
            return shape.style.filled || !(p.x > l + reach && p.x < r - reach && p.y > t + reach && p.y < btm - reach);
        }
        case InkTool::Ellipse: {
            const PointF centre{(a.x + b.x) / 2, (a.y + b.y) / 2};
            const float rx = std::fabs(b.x - a.x) / 2, ry = std::fabs(b.y - a.y) / 2;
            if (!insideEllipse(p, centre, rx + reach, ry + reach)) return false;
            return shape.style.filled || !insideEllipse(p, centre, rx - reach, ry - reach);
        }
        case InkTool::Text: {
            const RectF box = shapeBounds(shape);
            return insideBox(p, box.x - tolerance, box.y - tolerance, box.right() + tolerance,
                             box.bottom() + tolerance);
        }
        case InkTool::Select:
        case InkTool::Eraser:
        case InkTool::Cursor:
            break;
    }
    return false;
}

PointF constrain(InkTool tool, PointF from, PointF to) {
    const float dx = to.x - from.x, dy = to.y - from.y;
    if (tool == InkTool::Rectangle || tool == InkTool::Ellipse) {
        const float side = std::max(std::fabs(dx), std::fabs(dy));
        return {from.x + std::copysign(side, dx), from.y + std::copysign(side, dy)};
    }
    if (tool != InkTool::Line && tool != InkTool::Arrow) return to;
    // Направления заданы таблицей: горизонталь и вертикаль получаются без погрешности.
    constexpr float k = std::numbers::sqrt2_v<float> / 2;
    static constexpr PointF kDirections[8] = {{1, 0}, {k, k}, {0, 1}, {-k, k}, {-1, 0}, {-k, -k}, {0, -1}, {k, -k}};
    const long octant = std::lround(std::atan2(dy, dx) / (std::numbers::pi_v<float> / 4));
    const PointF direction = kDirections[static_cast<std::size_t>((octant + 8) % 8)];
    const float length = std::hypot(dx, dy);
    return {from.x + direction.x * length, from.y + direction.y * length};
}

std::vector<BezierSegment> smoothStroke(const std::vector<PointF>& points) {
    if (points.size() < 2) return {};
    std::vector<PointF> nodes{points.front()};
    for (std::size_t i = 1; i + 1 < points.size(); ++i) {
        if (distance(nodes.back(), points[i]) >= kMinStep) nodes.push_back(points[i]);
    }
    // Конец штриха сохраняется точно; слишком близкий к нему узел уступает место.
    const PointF last = points.back();
    if (nodes.size() > 1 && distance(nodes.back(), last) < kMinStep) nodes.back() = last;
    else if (!(nodes.back() == last)) nodes.push_back(last);

    std::vector<BezierSegment> result;
    for (std::size_t i = 0; i + 1 < nodes.size(); ++i) {
        const PointF p0 = nodes[i > 0 ? i - 1 : i], p1 = nodes[i], p2 = nodes[i + 1];
        const PointF p3 = nodes[i + 2 < nodes.size() ? i + 2 : i + 1];
        // Катмулл–Ром, переписанный в опорные точки Безье.
        result.push_back({{p1.x + (p2.x - p0.x) / 6, p1.y + (p2.y - p0.y) / 6},
                          {p2.x - (p3.x - p1.x) / 6, p2.y - (p3.y - p1.y) / 6},
                          p2});
    }
    return result;
}

}  // namespace sk
