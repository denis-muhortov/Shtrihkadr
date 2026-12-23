#include "overlay_draw.h"

#include <algorithm>
#include <cmath>

#include "../controls/icon_geometry.h"
#include "../controls/svg_path.h"

namespace sk {
namespace {

D2D1_COLOR_F rgb(std::uint32_t value, float alpha = 1.0f) { return D2D1::ColorF(value, alpha); }

D2D1_COLOR_F system(int index) {
    const COLORREF c = ::GetSysColor(index);
    return D2D1::ColorF(static_cast<float>(GetRValue(c)) / 255.0f, static_cast<float>(GetGValue(c)) / 255.0f,
                        static_cast<float>(GetBValue(c)) / 255.0f);
}

winrt::com_ptr<IDWriteTextLayout> layoutOf(IDWriteFactory5& factory, const std::wstring& text, const TextLook& look,
                                           float width, float height) {
    winrt::com_ptr<IDWriteTextFormat> format;
    winrt::check_hresult(factory.CreateTextFormat(L"Segoe UI", nullptr, look.weight, DWRITE_FONT_STYLE_NORMAL,
                                                  DWRITE_FONT_STRETCH_NORMAL, std::max(1.0f, look.size), L"ru-ru",
                                                  format.put()));
    winrt::check_hresult(format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP));
    winrt::com_ptr<IDWriteTextLayout> layout;
    winrt::check_hresult(factory.CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), format.get(), width,
                                                  height, layout.put()));
    return layout;
}

winrt::com_ptr<ID2D1SolidColorBrush> solid(ID2D1RenderTarget& target, const D2D1_COLOR_F& color) {
    winrt::com_ptr<ID2D1SolidColorBrush> brush;
    winrt::check_hresult(target.CreateSolidColorBrush(color, brush.put()));
    return brush;
}

}  // namespace

OverlayColors overlayColors(bool dark, bool highContrast) {
    if (highContrast) {
        return {system(COLOR_WINDOW),    system(COLOR_WINDOWTEXT), system(COLOR_WINDOWTEXT),
                system(COLOR_WINDOWTEXT), system(COLOR_WINDOWTEXT), system(COLOR_BTNFACE),
                system(COLOR_HIGHLIGHT), system(COLOR_HIGHLIGHTTEXT), system(COLOR_HIGHLIGHT),
                system(COLOR_HIGHLIGHTTEXT)};
    }
    if (dark) {
        return {rgb(0x192B2A), rgb(0x536A65), rgb(0xEFF9F4), rgb(0xADBFBA), rgb(0x455D58),
                rgb(0x263B39), rgb(0x92E2C5), rgb(0x153B34), rgb(0x92E2C5), rgb(0x153B34)};
    }
    return {rgb(0xFFFFFF), rgb(0x18332F, 0.16f), rgb(0x18332F), rgb(0x4B645F), rgb(0xD7E3DF),
            rgb(0xF0F4F1), rgb(0xE4F5ED),        rgb(0x10594D), rgb(0x157362), rgb(0xFFFFFF)};
}

D2D1_SIZE_F textExtent(IDWriteFactory5& factory, const std::wstring& text, const TextLook& look) {
    const auto layout = layoutOf(factory, text, look, 8192.0f, 8192.0f);
    DWRITE_TEXT_METRICS metrics{};
    winrt::check_hresult(layout->GetMetrics(&metrics));
    return D2D1::SizeF(std::ceil(metrics.widthIncludingTrailingWhitespace), std::ceil(metrics.height));
}

void drawLabel(ID2D1RenderTarget& target, IDWriteFactory5& factory, const std::wstring& text, const D2D1_RECT_F& box,
               const TextLook& look, const D2D1_COLOR_F& color) {
    const auto layout = layoutOf(factory, text, look, std::max(0.0f, box.right - box.left),
                                 std::max(0.0f, box.bottom - box.top));
    winrt::check_hresult(layout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER));
    winrt::check_hresult(layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER));
    target.DrawTextLayout(D2D1::Point2F(box.left, box.top), layout.get(), solid(target, color).get());
}

void fillRounded(ID2D1RenderTarget& target, const D2D1_RECT_F& box, float radius, const D2D1_COLOR_F& color) {
    target.FillRoundedRectangle(D2D1::RoundedRect(box, radius, radius), solid(target, color).get());
}

void strokeRounded(ID2D1RenderTarget& target, const D2D1_RECT_F& box, float radius, const D2D1_COLOR_F& color,
                   float width) {
    target.DrawRoundedRectangle(D2D1::RoundedRect(box, radius, radius), solid(target, color).get(), width);
}

D2D1_RECT_F drawPill(ID2D1RenderTarget& target, IDWriteFactory5& factory, const std::wstring& text, float cx,
                     float top, float scale, const OverlayColors& colors, SizeI limit) {
    const TextLook look{13 * scale};
    const D2D1_SIZE_F extent = textExtent(factory, text, look);
    const float w = extent.width + 24 * scale, h = extent.height + 12 * scale;
    const float x = std::clamp(cx - w / 2, 0.0f, std::max(0.0f, static_cast<float>(limit.w) - w));
    const float y = std::clamp(top, 0.0f, std::max(0.0f, static_cast<float>(limit.h) - h));
    const D2D1_RECT_F box = D2D1::RectF(x, y, x + w, y + h);
    fillRounded(target, box, 10 * scale, colors.surface);
    strokeRounded(target, box, 10 * scale, colors.stroke, scale);
    drawLabel(target, factory, text, box, look, colors.text);
    return box;
}

winrt::com_ptr<ID2D1PathGeometry> iconOutline(ID2D1Factory& factory, Icon icon, float side) {
    try {
        std::wstring data = iconPathData(icon, side);
        // Префикс правила заливки XAML разборщику контуров не нужен.
        if (data.size() > 2 && data[0] == L'F') data.erase(0, 2);
        winrt::com_ptr<ID2D1PathGeometry> geometry;
        winrt::check_hresult(factory.CreatePathGeometry(geometry.put()));
        winrt::com_ptr<ID2D1GeometrySink> sink;
        winrt::check_hresult(geometry->Open(sink.put()));
        sink->SetFillMode(D2D1_FILL_MODE_WINDING);
        const bool ok = parseSvgPath(data, true, sink.get());
        winrt::check_hresult(sink->Close());
        return ok ? geometry : nullptr;
    } catch (const winrt::hresult_error&) {
        return nullptr;
    }
}

}  // namespace sk
