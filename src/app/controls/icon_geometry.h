#pragma once
#include <string>

#include "../../core/ui/icons.h"

namespace sk {

// Контур пиктограммы для PathIcon: обводки SVG превращены в заливку средствами Direct2D, поэтому
// цвет наследуется от Foreground элемента, а форма, скругления и толщина сохраняются.
// Поле 24 × 24 входит в границы контура, так что значки не «прыгают» по размеру.
std::wstring iconPathData(Icon icon, float size);

}  // namespace sk
