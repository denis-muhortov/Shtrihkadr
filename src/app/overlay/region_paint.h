#pragma once
// Вид одного монитора при выделении: стоп-кадр или живой экран, затемнение, рамка, перекрестие.
#include <optional>
#include <string>

#include "region_bar.h"

namespace sk {

struct RegionPicture {
    ID2D1Bitmap* frozen = nullptr;    // nullptr — живой экран под прозрачным окном
    std::optional<RectI> rect;
    std::optional<PointF> crosshair;  // до начала выделения
    const RegionBarModel* bar = nullptr;  // только на активном мониторе
    bool edgeHint = false;
    float scale = 1;
    OverlayColors colors{};
};

inline constexpr wchar_t kOneMonitorHint[] = L"Одна область — один монитор";

void paintRegion(ID2D1RenderTarget& target, IDWriteFactory5& factory, SizeI screen, const RegionPicture& picture);

}  // namespace sk
