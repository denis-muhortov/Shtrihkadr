// Разметка пользователя: штрихи, фигуры, стрелки и подписи.
#include "ink_renderer.h"

#include <algorithm>
#include <cmath>
#include <new>
#include <utility>

#include "ink_draw.h"

namespace sk {
namespace {

constexpr float kMarkerOpacity = 0.4f;
constexpr std::size_t kBrushLimit = 256;
constexpr std::uint32_t kDarkHalo = 0xFF14211F;
constexpr std::uint32_t kLightHalo = 0xFFFFFFFF;

bool darkColor(std::uint32_t argb) {
    const float luma = 0.2126f * static_cast<float>((argb >> 16) & 0xFF) +
                       0.7152f * static_cast<float>((argb >> 8) & 0xFF) + 0.0722f * static_cast<float>(argb & 0xFF);
    return luma < 90.0f;
}

D2D1_RECT_F box(PointF a, PointF b) {
    return D2D1::RectF(std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x), std::max(a.y, b.y));
}

// Ломаная из готовой геометрии; fill заполняет приёмник.
template <class Fill>
winrt::com_ptr<ID2D1PathGeometry> path(ID2D1Factory& factory, const Fill& fill) {
    winrt::com_ptr<ID2D1PathGeometry> geometry;
    winrt::check_hresult(factory.CreatePathGeometry(geometry.put()));
    winrt::com_ptr<ID2D1GeometrySink> sink;
    winrt::check_hresult(geometry->Open(sink.put()));
    fill(*sink);
    winrt::check_hresult(sink->Close());
    return geometry;
}

// Открытые методы отрисовщика не бросают: причина запоминается для композитора.
template <class Body>
void contained(HRESULT& failure, const Body& body) {
    HRESULT hr = S_OK;
    try {
        body();
    } catch (const winrt::hresult_error& error) {
        hr = error.code();
    } catch (const std::bad_alloc&) {
        hr = E_OUTOFMEMORY;
    }
    if (FAILED(hr) && SUCCEEDED(failure)) failure = hr;
}

}  // namespace

InkRenderer::InkRenderer(winrt::com_ptr<ID2D1DeviceContext5> context, winrt::com_ptr<IDWriteFactory5> dwrite)
    : context_(std::move(context)), dwrite_(std::move(dwrite)) {
    if (!context_) {
        failure_ = E_POINTER;
        return;
    }
    context_->GetFactory(factory_.put());
    const auto round = D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
                                                   D2D1_LINE_JOIN_ROUND);
    const HRESULT hr = factory_->CreateStrokeStyle(round, nullptr, 0, round_.put());
    if (FAILED(hr)) failure_ = hr;
}

winrt::com_ptr<ID2D1SolidColorBrush> InkRenderer::brush(std::uint32_t argb) {
    const auto found = brushes_.find(argb);
    if (found != brushes_.end()) return found->second;
    if (brushes_.size() >= kBrushLimit) brushes_.clear();
    winrt::com_ptr<ID2D1SolidColorBrush> created;
    winrt::check_hresult(context_->CreateSolidColorBrush(colorOf(argb), created.put()));
    brushes_.emplace(argb, created);
    return created;
}

void InkRenderer::draw(const std::vector<InkShape>& shapes) {
    if (!context_) return;
    for (const InkShape& shape : shapes) contained(failure_, [&] { drawShape(shape); });
}

void InkRenderer::drawShape(const InkShape& shape) {
    if (shape.points.empty()) return;
    const InkStyle& style = shape.style;
    const float width = std::max(1.0f, style.width);
    const PointF a = shape.points.front(), b = shape.points.back();
    switch (shape.tool) {
        case InkTool::Pen:
            drawStroke(shape, brush(style.color).get());
            break;
        case InkTool::Marker:
            drawStroke(shape, brush(withOpacity(style.color, kMarkerOpacity)).get());
            break;
        case InkTool::Line:
            context_->DrawLine(pointOf(a), pointOf(b), brush(style.color).get(), width, round_.get());
            break;
        case InkTool::Arrow:
            drawArrow(shape, brush(style.color).get());
            break;
        case InkTool::Rectangle: {
            const auto paint = brush(style.color);
            if (style.filled) context_->FillRectangle(box(a, b), paint.get());
            context_->DrawRectangle(box(a, b), paint.get(), width, round_.get());
            break;
        }
        case InkTool::Ellipse: {
            const auto paint = brush(style.color);
            const auto ellipse = D2D1::Ellipse(D2D1::Point2F((a.x + b.x) / 2, (a.y + b.y) / 2),
                                               std::fabs(b.x - a.x) / 2, std::fabs(b.y - a.y) / 2);
            if (style.filled) context_->FillEllipse(ellipse, paint.get());
            context_->DrawEllipse(ellipse, paint.get(), width, round_.get());
            break;
        }
        case InkTool::Text:
            drawText(shape);
            break;
        case InkTool::Select:
        case InkTool::Eraser:
        case InkTool::Cursor:
            break;
    }
}

void InkRenderer::drawStroke(const InkShape& shape, ID2D1Brush* paint) {
    const float width = std::max(1.0f, shape.style.width);
    const auto segments = smoothStroke(shape.points);
    if (segments.empty()) {
        const PointF at = shape.points.front();
        context_->FillEllipse(D2D1::Ellipse(pointOf(at), width / 2, width / 2), paint);
        return;
    }
    // Весь штрих одной геометрией: полупрозрачный маркер не темнеет на самопересечениях.
    const auto geometry = path(*factory_, [&](ID2D1GeometrySink& sink) {
        sink.BeginFigure(pointOf(shape.points.front()), D2D1_FIGURE_BEGIN_HOLLOW);
        for (const BezierSegment& s : segments) {
            sink.AddBezier(D2D1::BezierSegment(pointOf(s.c1), pointOf(s.c2), pointOf(s.end)));
        }
        sink.EndFigure(D2D1_FIGURE_END_OPEN);
    });
    context_->DrawGeometry(geometry.get(), paint, width, round_.get());
}

void InkRenderer::drawArrow(const InkShape& shape, ID2D1Brush* paint) {
    const float width = std::max(1.0f, shape.style.width);
    const PointF from = shape.points.front(), to = shape.points.back();
    const ArrowHead head = arrowHead(from, to, shape.style.width);
    const auto geometry = path(*factory_, [&](ID2D1GeometrySink& sink) {
        sink.BeginFigure(pointOf(from), D2D1_FIGURE_BEGIN_HOLLOW);
        sink.AddLine(pointOf(to));
        sink.EndFigure(D2D1_FIGURE_END_OPEN);
        sink.BeginFigure(pointOf(head.left), D2D1_FIGURE_BEGIN_HOLLOW);
        sink.AddLine(pointOf(to));
        sink.AddLine(pointOf(head.right));
        sink.EndFigure(D2D1_FIGURE_END_OPEN);
    });
    context_->DrawGeometry(geometry.get(), paint, width, round_.get());
}

void InkRenderer::drawText(const InkShape& shape) {
    if (shape.text.empty()) return;
    const auto layout = textLayout(*dwrite_, shape.text, shape.style.fontSize);
    const PointF origin = shape.points.front();
    // Подложка-обводка: несколько слабых копий по кругу дают мягкий край без расчёта контуров глифов.
    const std::uint32_t halo = darkColor(shape.style.color) ? kLightHalo : kDarkHalo;
    const float alpha = static_cast<float>(shape.style.color >> 24) / 255.0f;
    const float radius = std::max(1.0f, shape.style.fontSize / 18.0f);
    constexpr float kDiagonal = 0.7071f;
    static constexpr float kOffsets[8][2] = {{1, 0},  {kDiagonal, kDiagonal},   {0, 1},  {-kDiagonal, kDiagonal},
                                             {-1, 0}, {-kDiagonal, -kDiagonal}, {0, -1}, {kDiagonal, -kDiagonal}};
    for (const auto& [ring, opacity] : {std::pair{2.0f, 0.08f}, std::pair{1.0f, 0.28f}}) {
        const auto paint = brush(withOpacity(halo, opacity * alpha));
        for (const auto& offset : kOffsets) {
            context_->DrawTextLayout(
                D2D1::Point2F(origin.x + offset[0] * radius * ring, origin.y + offset[1] * radius * ring),
                layout.get(), paint.get(), D2D1_DRAW_TEXT_OPTIONS_NONE);
        }
    }
    context_->DrawTextLayout(pointOf(origin), layout.get(), brush(shape.style.color).get(),
                             D2D1_DRAW_TEXT_OPTIONS_NONE);
}

void InkRenderer::drawSelection(const RectF& bounds, float scale) {
    if (!context_) return;
    contained(failure_, [&] {
        const float unit = std::max(1.0f, scale);
        const auto rect = box({bounds.x, bounds.y}, {bounds.right(), bounds.bottom()});
        auto properties = D2D1::StrokeStyleProperties();
        properties.dashStyle = D2D1_DASH_STYLE_DASH;
        winrt::com_ptr<ID2D1StrokeStyle> dashed;
        winrt::check_hresult(factory_->CreateStrokeStyle(properties, nullptr, 0, dashed.put()));
        const auto light = brush(kLightHalo), dark = brush(kDarkHalo);
        context_->DrawRectangle(rect, light.get(), 2 * unit);
        context_->DrawRectangle(rect, dark.get(), 1 * unit, dashed.get());
        const float half = 4 * unit;
        const float xs[3] = {rect.left, (rect.left + rect.right) / 2, rect.right};
        const float ys[3] = {rect.top, (rect.top + rect.bottom) / 2, rect.bottom};
        for (int row = 0; row < 3; ++row) {
            for (int column = 0; column < 3; ++column) {
                if (row == 1 && column == 1) continue;
                const auto handle =
                    D2D1::RectF(xs[column] - half, ys[row] - half, xs[column] + half, ys[row] + half);
                context_->FillRectangle(handle, light.get());
                context_->DrawRectangle(handle, dark.get(), unit);
            }
        }
    });
}

SizeI InkRenderer::measureText(const std::wstring& text, float fontSize) {
    SizeI size;
    if (text.empty() || !dwrite_) return size;
    contained(failure_, [&] {
        const auto layout = textLayout(*dwrite_, text, fontSize);
        DWRITE_TEXT_METRICS metrics{};
        winrt::check_hresult(layout->GetMetrics(&metrics));
        size = {static_cast<int>(std::ceil(metrics.widthIncludingTrailingWhitespace)),
                static_cast<int>(std::ceil(metrics.height))};
    });
    return size;
}

void InkRenderer::resetResources() {
    brushes_.clear();
    cursorBitmap_ = nullptr;
    cursorInvert_ = nullptr;
    cursorKey_ = 0;
}

}  // namespace sk
