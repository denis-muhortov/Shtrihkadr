#pragma once
#include <map>
#include <vector>

#include "../capture/graphics_device.h"
#include "scene.h"

namespace sk {

// Рисует разметку одинаково в ролике, на холсте поверх рабочего стола и в редакторе снимка.
// Привязан к одному контексту Direct2D и одному потоку.
class InkRenderer {
public:
    InkRenderer(winrt::com_ptr<ID2D1DeviceContext5> context, winrt::com_ptr<IDWriteFactory5> dwrite);

    void draw(const std::vector<InkShape>& shapes);
    void drawPointer(const PointerState& state, const PointerStyle& style);
    void drawSelection(const RectF& bounds, float scale);  // рамка выбранного объекта; в экспорт не попадает
    SizeI measureText(const std::wstring& text, float fontSize);
    void resetResources();  // после потери устройства

private:
    void drawShape(const InkShape& shape);
    void drawArrow(const InkShape& shape, ID2D1Brush* brush);
    void drawStroke(const InkShape& shape, ID2D1Brush* brush);
    winrt::com_ptr<ID2D1SolidColorBrush> brush(std::uint32_t argb);

    winrt::com_ptr<ID2D1DeviceContext5> context_;
    winrt::com_ptr<IDWriteFactory5> dwrite_;
    winrt::com_ptr<ID2D1Factory> factory_;
    winrt::com_ptr<ID2D1StrokeStyle> round_;
    std::map<std::uint32_t, winrt::com_ptr<ID2D1SolidColorBrush>> brushes_;
    winrt::com_ptr<ID2D1Bitmap1> cursorBitmap_;
    winrt::com_ptr<ID2D1Bitmap1> cursorInvert_;
    std::uint64_t cursorKey_ = 0;
};

}  // namespace sk
