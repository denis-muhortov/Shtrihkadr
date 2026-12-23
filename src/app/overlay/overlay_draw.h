#pragma once
// Общие мелочи отрисовки наложений: цвета темы, подписи, значки набора.
#include "../../engine/capture/graphics_device.h"

#include <string>

#include "../../core/ui/icons.h"

namespace sk {

// Значения из theme/Colors.xaml: у окон без XAML нет доступа к его ресурсам.
struct OverlayColors {
    D2D1_COLOR_F surface, stroke, text, secondary, divider, hover, activeBack, activeFore, accent, accentFore;
};
OverlayColors overlayColors(bool dark, bool highContrast);

struct TextLook {
    float size = 14;  // физические пиксели
    DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_NORMAL;
};
D2D1_SIZE_F textExtent(IDWriteFactory5& factory, const std::wstring& text, const TextLook& look);
// Строка по центру прямоугольника, без переноса.
void drawLabel(ID2D1RenderTarget& target, IDWriteFactory5& factory, const std::wstring& text, const D2D1_RECT_F& box,
               const TextLook& look, const D2D1_COLOR_F& color);
void fillRounded(ID2D1RenderTarget& target, const D2D1_RECT_F& box, float radius, const D2D1_COLOR_F& color);
void strokeRounded(ID2D1RenderTarget& target, const D2D1_RECT_F& box, float radius, const D2D1_COLOR_F& color,
                   float width);
// Всплывающая плашка с текстом: подсказка инструмента или сообщение. (cx, top) — середина верхнего края.
// Плашка не выходит за пределы limit.
D2D1_RECT_F drawPill(ID2D1RenderTarget& target, IDWriteFactory5& factory, const std::wstring& text, float cx,
                     float top, float scale, const OverlayColors& colors, SizeI limit);
// Контур пиктограммы набора размером side × side от начала координат; nullptr при ошибке.
winrt::com_ptr<ID2D1PathGeometry> iconOutline(ID2D1Factory& factory, Icon icon, float side);

}  // namespace sk
