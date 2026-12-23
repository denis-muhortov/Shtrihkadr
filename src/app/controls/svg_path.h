#pragma once
#include <d2d1_1.h>

#include <string_view>

namespace sk {

// Разбор атрибута d из SVG: команды M L H V C Q A Z, абсолютные и относительные. false при ошибке.
bool parseSvgPath(std::wstring_view data, bool filled, ID2D1GeometrySink* sink);

}  // namespace sk
