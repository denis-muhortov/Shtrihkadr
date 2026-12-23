#include "pch.h"
#include "editor_overlay.h"

#include <algorithm>
#include <cmath>

namespace sk {
namespace {

namespace mux = winrt::Microsoft::UI::Xaml;
namespace muxc = winrt::Microsoft::UI::Xaml::Controls;
namespace muxs = winrt::Microsoft::UI::Xaml::Shapes;
using winrt::Windows::Foundation::Point;

constexpr std::uint32_t kDark = 0xFF14211F;
constexpr std::uint32_t kLight = 0xFFFFFFFF;

void put(muxc::Canvas const& layer, mux::UIElement const& element, float x, float y) {
    muxc::Canvas::SetLeft(element, x);
    muxc::Canvas::SetTop(element, y);
    layer.Children().Append(element);
}

void stroke(muxs::Shape const& shape, std::uint32_t argb, double width, float opacity = 1.0f) {
    shape.Stroke(argbBrush(argb, opacity));
    shape.StrokeThickness(width);
    shape.StrokeLineJoin(mux::Media::PenLineJoin::Round);
    shape.StrokeStartLineCap(mux::Media::PenLineCap::Round);
    shape.StrokeEndLineCap(mux::Media::PenLineCap::Round);
}

muxs::Rectangle box(const RectF& r) {
    muxs::Rectangle shape;
    shape.Width(std::max(0.0f, r.w));
    shape.Height(std::max(0.0f, r.h));
    return shape;
}

void addHandles(muxc::Canvas const& screen, const RectF& r) {
    constexpr float kHalf = 5;
    const float xs[3] = {r.x, r.x + r.w / 2, r.right()};
    const float ys[3] = {r.y, r.y + r.h / 2, r.bottom()};
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) {
            if (row == 1 && column == 1) continue;
            auto handle = box({0, 0, 2 * kHalf, 2 * kHalf});
            handle.Fill(argbBrush(kLight));
            stroke(handle, kDark, 1.5);
            put(screen, handle, xs[column] - kHalf, ys[row] - kHalf);
        }
    }
}

}  // namespace

winrt::Windows::UI::Color argbColor(std::uint32_t argb, float opacity) {
    const float alpha = static_cast<float>(argb >> 24) * std::clamp(opacity, 0.0f, 1.0f);
    return {static_cast<std::uint8_t>(std::lround(alpha)), static_cast<std::uint8_t>((argb >> 16) & 0xFF),
            static_cast<std::uint8_t>((argb >> 8) & 0xFF), static_cast<std::uint8_t>(argb & 0xFF)};
}

mux::Media::SolidColorBrush argbBrush(std::uint32_t argb, float opacity) {
    return mux::Media::SolidColorBrush(argbColor(argb, opacity));
}

void addInkPreview(muxc::Canvas const& world, const InkShape& shape) {
    if (shape.points.empty()) return;
    const InkStyle& style = shape.style;
    const double width = std::max(1.0f, style.width);
    const float half = static_cast<float>(width / 2);
    const PointF a = shape.points.front(), b = shape.points.back();
    const RectF frame{std::min(a.x, b.x), std::min(a.y, b.y), std::fabs(b.x - a.x), std::fabs(b.y - a.y)};
    const RectF outer{frame.x - half, frame.y - half, frame.w + 2 * half, frame.h + 2 * half};

    switch (shape.tool) {
    case InkTool::Pen:
    case InkTool::Marker: {
        muxs::Polyline line;
        for (const PointF& p : shape.points) line.Points().Append(Point{p.x, p.y});
        if (shape.points.size() == 1) line.Points().Append(Point{a.x + 0.1f, a.y});
        stroke(line, style.color, width, shape.tool == InkTool::Marker ? 0.4f : 1.0f);
        world.Children().Append(line);
        break;
    }
    case InkTool::Line:
    case InkTool::Arrow: {
        muxs::Polyline line;
        line.Points().Append(Point{a.x, a.y});
        line.Points().Append(Point{b.x, b.y});
        if (shape.tool == InkTool::Arrow) {
            const ArrowHead head = arrowHead(a, b, style.width);
            line.Points().Append(Point{head.left.x, head.left.y});
            line.Points().Append(Point{b.x, b.y});
            line.Points().Append(Point{head.right.x, head.right.y});
        }
        stroke(line, style.color, width);
        world.Children().Append(line);
        break;
    }
    case InkTool::Rectangle: {
        auto rect = box(outer);
        stroke(rect, style.color, width);
        if (style.filled) rect.Fill(argbBrush(style.color));
        put(world, rect, outer.x, outer.y);
        break;
    }
    case InkTool::Ellipse: {
        muxs::Ellipse ellipse;
        ellipse.Width(outer.w);
        ellipse.Height(outer.h);
        stroke(ellipse, style.color, width);
        if (style.filled) ellipse.Fill(argbBrush(style.color));
        put(world, ellipse, outer.x, outer.y);
        break;
    }
    case InkTool::Text: {
        muxc::TextBlock text;
        text.FontFamily(mux::Media::FontFamily(L"Segoe UI"));
        text.FontWeight(winrt::Windows::UI::Text::FontWeight{600});
        text.FontSize(std::max(1.0f, style.fontSize));
        text.Foreground(argbBrush(style.color));
        text.Text(shape.text);
        put(world, text, a.x, a.y);
        break;
    }
    default: break;
    }
}

void addFrame(muxc::Canvas const& screen, const RectF& r, bool handles) {
    auto under = box(r);
    stroke(under, kLight, 3);
    put(screen, under, r.x, r.y);
    auto dashed = box(r);
    stroke(dashed, kDark, 1);
    mux::Media::DoubleCollection dashes;
    dashes.Append(4);
    dashes.Append(3);
    dashed.StrokeDashArray(dashes);
    put(screen, dashed, r.x, r.y);
    if (handles) addHandles(screen, r);
}

void addCropShade(muxc::Canvas const& screen, const RectF& image, const RectF& crop, bool handles) {
    const RectF parts[4] = {
        {image.x, image.y, image.w, crop.y - image.y},
        {image.x, crop.bottom(), image.w, image.bottom() - crop.bottom()},
        {image.x, crop.y, crop.x - image.x, crop.h},
        {crop.right(), crop.y, image.right() - crop.right(), crop.h},
    };
    for (const RectF& part : parts) {
        if (part.w <= 0 || part.h <= 0) continue;
        auto shade = box(part);
        shade.Fill(argbBrush(kDark, 0.72f));
        put(screen, shade, part.x, part.y);
    }
    addFrame(screen, crop, handles);
}

}  // namespace sk
