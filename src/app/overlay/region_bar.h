#pragma once
// Полоса у рамки: размер, пропорции, «Последняя область», «Готово» и «Отмена». Direct2D + DirectWrite.
#include <optional>
#include <string>
#include <vector>

#include "overlay_draw.h"
#include "region_state.h"

namespace sk {

struct RegionBarModel {
    std::optional<RectI> rect;  // рамка в пикселях монитора
    RectI work;                 // рабочая область в тех же координатах
    SizeI screen;
    float scale = 1;
    RegionAspect aspect = RegionAspect::Free;
    RegionEntry entry;
    std::optional<RegionItem> hover;
    bool hasLast = false;
    bool canConfirm = false;
};

struct RegionBar {
    D2D1_RECT_F frame{};
    D2D1_RECT_F cross{};  // знак «×» между числами
    D2D1_RECT_F items[kRegionItems]{};
};

RegionBar layoutRegionBar(IDWriteFactory5& factory, const RegionBarModel& model);
std::optional<RegionItem> regionItemAt(const RegionBar& bar, PointF at);
bool regionItemEnabled(const RegionBarModel& model, RegionItem item);
std::wstring regionItemName(RegionItem item);  // подсказка и имя для экранного диктора
void paintRegionBar(ID2D1RenderTarget& target, IDWriteFactory5& factory, const RegionBar& bar,
                    const RegionBarModel& model, const OverlayColors& colors);

}  // namespace sk
