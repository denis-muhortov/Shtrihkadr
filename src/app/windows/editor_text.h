#pragma once
#include <string>

#include "../../core/geometry/geometry.h"

namespace sk {

// Размер подписи тем же DirectWrite, которым её рисует отрисовщик: без него по тексту не попасть мышью.
SizeI measureLabel(const std::wstring& text, float fontSize);

}  // namespace sk
