#include "region_paint.h"

namespace sk {
namespace {

constexpr float kShade = 0.45f;

void paintShade(ID2D1RenderTarget& target, SizeI screen, const std::optional<RectI>& rect) {
    winrt::com_ptr<ID2D1SolidColorBrush> brush;
    winrt::check_hresult(target.CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, kShade), brush.put()));
    const float w = static_cast<float>(screen.w), h = static_cast<float>(screen.h);
    if (!rect) {
        target.FillRectangle(D2D1::RectF(0, 0, w, h), brush.get());
        return;
    }
    const float left = static_cast<float>(rect->x), top = static_cast<float>(rect->y);
    const float right = static_cast<float>(rect->right()), bottom = static_cast<float>(rect->bottom());
    target.FillRectangle(D2D1::RectF(0, 0, w, top), brush.get());
    target.FillRectangle(D2D1::RectF(0, bottom, w, h), brush.get());
    target.FillRectangle(D2D1::RectF(0, top, left, bottom), brush.get());
    target.FillRectangle(D2D1::RectF(right, top, w, bottom), brush.get());
}

// Светлая линия с тёмной каймой читается на любом содержимом. Всё снаружи рамки: внутри пиксели видны целиком.
void paintFrame(ID2D1RenderTarget& target, const RectI& rect, float s) {
    winrt::com_ptr<ID2D1SolidColorBrush> light, dark;
    winrt::check_hresult(target.CreateSolidColorBrush(D2D1::ColorF(0xFFFFFF), light.put()));
    winrt::check_hresult(target.CreateSolidColorBrush(D2D1::ColorF(0x14211F), dark.put()));
    const auto around = [&rect](float out) {
        return D2D1::RectF(static_cast<float>(rect.x) - out, static_cast<float>(rect.y) - out,
                           static_cast<float>(rect.right()) + out, static_cast<float>(rect.bottom()) + out);
    };
    target.DrawRectangle(around(s / 2), light.get(), s);
    target.DrawRectangle(around(s * 1.5f), dark.get(), s);
    const float half = 4.5f * s;
    for (const RegionHandle handle :
         {RegionHandle::TopLeft, RegionHandle::Top, RegionHandle::TopRight, RegionHandle::Right,
          RegionHandle::BottomRight, RegionHandle::Bottom, RegionHandle::BottomLeft, RegionHandle::Left}) {
        const PointI c = RegionEditor::handleCenter(rect, handle);
        const D2D1_RECT_F box = D2D1::RectF(static_cast<float>(c.x) - half, static_cast<float>(c.y) - half,
                                            static_cast<float>(c.x) + half, static_cast<float>(c.y) + half);
        target.FillRectangle(box, light.get());
        target.DrawRectangle(box, dark.get(), s);
    }
}

void paintCrosshair(ID2D1RenderTarget& target, SizeI screen, PointF at, float s) {
    winrt::com_ptr<ID2D1SolidColorBrush> light, dark;
    winrt::check_hresult(target.CreateSolidColorBrush(D2D1::ColorF(0xFFFFFF, 0.9f), light.put()));
    winrt::check_hresult(target.CreateSolidColorBrush(D2D1::ColorF(0x14211F, 0.8f), dark.put()));
    const float w = static_cast<float>(screen.w), h = static_cast<float>(screen.h);
    target.DrawLine({at.x + s, 0}, {at.x + s, h}, dark.get(), s);
    target.DrawLine({0, at.y + s}, {w, at.y + s}, dark.get(), s);
    target.DrawLine({at.x, 0}, {at.x, h}, light.get(), s);
    target.DrawLine({0, at.y}, {w, at.y}, light.get(), s);
}

}  // namespace

void paintRegion(ID2D1RenderTarget& target, IDWriteFactory5& factory, SizeI screen, const RegionPicture& picture) {
    const float s = picture.scale;
    if (picture.frozen) {
        target.DrawBitmap(picture.frozen,
                          D2D1::RectF(0, 0, static_cast<float>(screen.w), static_cast<float>(screen.h)));
    }
    paintShade(target, screen, picture.rect);
    if (picture.rect) paintFrame(target, *picture.rect, s);
    if (picture.crosshair) paintCrosshair(target, screen, *picture.crosshair, s);
    if (!picture.bar) return;

    const RegionBarModel& model = *picture.bar;
    const RegionBar bar = layoutRegionBar(factory, model);
    paintRegionBar(target, factory, bar, model, picture.colors);
    if (picture.edgeHint && picture.rect) {
        const RectI& r = *picture.rect;
        const float above = static_cast<float>(r.y) - 40 * s;
        const bool barAbove = bar.frame.bottom <= static_cast<float>(r.y);
        const float top = above >= 0 && !barAbove ? above : static_cast<float>(r.y) + 12 * s;
        drawPill(target, factory, kOneMonitorHint, static_cast<float>(r.x) + static_cast<float>(r.w) / 2, top, s,
                 picture.colors, screen);
    }
    if (model.hover) {
        const D2D1_RECT_F& box = bar.items[static_cast<int>(*model.hover)];
        const float below = bar.frame.bottom + 6 * s;
        const float top = below + 30 * s <= static_cast<float>(screen.h) ? below : bar.frame.top - 34 * s;
        drawPill(target, factory, regionItemName(*model.hover), (box.left + box.right) / 2, top, s, picture.colors,
                 screen);
    }
}

}  // namespace sk
