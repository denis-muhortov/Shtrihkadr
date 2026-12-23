// Указатель и его эффекты: ореол, кольца кликов, курсор и подсказка сочетания.
#include <algorithm>
#include <cmath>
#include <new>
#include <vector>

#include "ink_draw.h"
#include "ink_renderer.h"

namespace sk {
namespace {

constexpr std::uint32_t kOutline = 0xFF1C2B2A;

D2D1_BITMAP_PROPERTIES1 cursorProperties() {
    D2D1_BITMAP_PROPERTIES1 properties{};
    properties.pixelFormat = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED);
    properties.dpiX = 96;
    properties.dpiY = 96;
    return properties;
}

}  // namespace

void InkRenderer::drawPointer(const PointerState& state, const PointerStyle& style) {
    if (!context_) return;
    HRESULT hr = S_OK;
    try {
        if (state.inside && style.halo) drawHalo(state, style);
        if (style.clicks) {
            for (const ClickRing& ring : state.rings) drawRing(ring, style);
        }
        if (state.inside && style.cursor && state.image) drawCursor(state);
        if (style.hints && !state.hint.empty() && state.hintOpacity > 0) drawHint(state, style);
    } catch (const winrt::hresult_error& error) {
        hr = error.code();
    } catch (const std::bad_alloc&) {
        hr = E_OUTOFMEMORY;
    }
    if (FAILED(hr) && SUCCEEDED(failure_)) failure_ = hr;
}

void InkRenderer::drawHalo(const PointerState& state, const PointerStyle& style) {
    if (style.haloRadius <= 0 || style.haloOpacity <= 0) return;
    const D2D1_GRADIENT_STOP stops[3] = {{0.0f, colorOf(style.haloColor, style.haloOpacity)},
                                         {0.7f, colorOf(style.haloColor, style.haloOpacity)},
                                         {1.0f, colorOf(style.haloColor, 0.0f)}};
    // Через базовый интерфейс: у DeviceContext одноимённые методы с другими параметрами.
    ID2D1RenderTarget* target = context_.get();
    winrt::com_ptr<ID2D1GradientStopCollection> collection;
    winrt::check_hresult(target->CreateGradientStopCollection(stops, 3, D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP,
                                                              collection.put()));
    const D2D1_POINT_2F centre = pointOf(state.at);
    winrt::com_ptr<ID2D1RadialGradientBrush> gradient;
    winrt::check_hresult(target->CreateRadialGradientBrush(
        D2D1::RadialGradientBrushProperties(centre, D2D1::Point2F(0, 0), style.haloRadius, style.haloRadius),
        D2D1::BrushProperties(), collection.get(), gradient.put()));
    context_->FillEllipse(D2D1::Ellipse(centre, style.haloRadius, style.haloRadius), gradient.get());
}

void InkRenderer::drawRing(const ClickRing& ring, const PointerStyle& style) {
    const float progress = std::clamp(ring.progress, 0.0f, 1.0f);
    // Уменьшенное движение: кольцо постоянного размера, только гаснет.
    const float radius = (style.reducedMotion ? 18.0f : 8.0f + 18.0f * progress) * style.scale;
    const float opacity = 1.0f - 0.75f * progress;
    const float width = 3.0f * style.scale;
    const auto outline = brush(withOpacity(kOutline, 0.7f * opacity));
    const auto accent = brush(withOpacity(style.haloColor | 0xFF000000u, opacity));
    const auto stroke = [&](float r) {
        const auto ellipse = D2D1::Ellipse(pointOf(ring.at), r, r);
        context_->DrawEllipse(ellipse, outline.get(), width + 2.0f * style.scale);
        context_->DrawEllipse(ellipse, accent.get(), width);
    };
    stroke(radius);
    if (ring.right) stroke(radius + 7.0f * style.scale);
}

void InkRenderer::drawCursor(const PointerState& state) {
    const CursorImage& image = *state.image;
    if (image.size.empty()) return;
    const std::size_t pixels = static_cast<std::size_t>(image.size.w) * static_cast<std::size_t>(image.size.h);
    if (image.bgra.size() < pixels * 4) return;

    if (image.key != cursorKey_ || !cursorBitmap_) {
        cursorBitmap_ = nullptr;
        cursorInvert_ = nullptr;
        cursorKey_ = 0;
        const auto size = D2D1::SizeU(static_cast<UINT32>(image.size.w), static_cast<UINT32>(image.size.h));
        const auto pitch = static_cast<UINT32>(image.size.w) * 4;
        const D2D1_BITMAP_PROPERTIES1 properties = cursorProperties();
        winrt::check_hresult(context_->CreateBitmap(size, image.bgra.data(), pitch, &properties, cursorBitmap_.put()));
        if (image.inverted.size() >= pixels &&
            std::any_of(image.inverted.begin(), image.inverted.end(), [](std::uint8_t v) { return v != 0; })) {
            // Белые непрозрачные точки в режиме MASK_INVERT инвертируют то, что под ними.
            std::vector<std::uint8_t> mask(pixels * 4, 0);
            for (std::size_t i = 0; i < pixels; ++i) {
                if (image.inverted[i] == 0) continue;
                std::fill_n(mask.begin() + static_cast<std::ptrdiff_t>(i * 4), 4, std::uint8_t{0xFF});
            }
            winrt::check_hresult(context_->CreateBitmap(size, mask.data(), pitch, &properties, cursorInvert_.put()));
        }
        cursorKey_ = image.key;
    }

    // Целые координаты: курсор не размывается.
    const float x = std::round(state.at.x - static_cast<float>(image.hotspot.x));
    const float y = std::round(state.at.y - static_cast<float>(image.hotspot.y));
    const auto destination =
        D2D1::RectF(x, y, x + static_cast<float>(image.size.w), y + static_cast<float>(image.size.h));
    context_->DrawBitmap(cursorBitmap_.get(), &destination, 1.0f, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR, nullptr,
                         nullptr);
    if (cursorInvert_) {
        const D2D1_POINT_2F offset = D2D1::Point2F(x, y);
        context_->DrawImage(cursorInvert_.get(), &offset, nullptr, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR,
                            D2D1_COMPOSITE_MODE_MASK_INVERT);
    }
}

void InkRenderer::drawHint(const PointerState& state, const PointerStyle& style) {
    const auto layout = textLayout(*dwrite_, state.hint, 22.0f * style.scale);
    DWRITE_TEXT_METRICS metrics{};
    winrt::check_hresult(layout->GetMetrics(&metrics));
    const D2D1_SIZE_U frame = context_->GetPixelSize();
    const float margin = 16.0f * style.scale, padX = 14.0f * style.scale, padY = 8.0f * style.scale;
    const float left = margin, bottom = static_cast<float>(frame.height) - margin;
    const float top = bottom - metrics.height - 2 * padY;
    const float opacity = std::clamp(state.hintOpacity, 0.0f, 1.0f);
    const auto plate = D2D1::RoundedRect(D2D1::RectF(left, top, left + metrics.width + 2 * padX, bottom),
                                         8.0f * style.scale, 8.0f * style.scale);
    context_->FillRoundedRectangle(plate, brush(withOpacity(kOutline, 0.88f * opacity)).get());
    context_->DrawTextLayout(D2D1::Point2F(left + padX, top + padY), layout.get(),
                             brush(withOpacity(0xFFFFFFFF, opacity)).get(), D2D1_DRAW_TEXT_OPTIONS_NONE);
}

}  // namespace sk
