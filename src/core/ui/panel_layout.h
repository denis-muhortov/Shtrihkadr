#pragma once
#include <optional>
#include <string>
#include <vector>

#include "../geometry/geometry.h"
#include "../settings/settings.h"

namespace sk {

struct MonitorArea {
    std::string id;     // имя устройства
    RectI bounds;       // физические пиксели виртуального рабочего стола
    RectI work;         // без панели задач
    unsigned dpi = 96;
    bool primary = false;
};

inline constexpr int kPanelMargin = 16;    // логический отступ от края
inline constexpr int kSnapDistance = 24;   // логическое расстояние прилипания

// Первый запуск: по центру верхнего края рабочей области основного монитора, отступ 16.
RectI defaultPanelRect(const MonitorArea& monitor, SizeI logicalSize);

// Положение по сохранённым настройкам; если монитора нет — видимая часть основного экрана.
RectI restorePanelRect(const std::vector<MonitorArea>& monitors, const PanelPlacement& placement, SizeI logicalSize);

// После перетаскивания: прилипание к краю и запоминание. rect изменяется на итоговый.
PanelPlacement settlePanel(const std::vector<MonitorArea>& monitors, RectI& rect);

// Прямоугольник полностью внутри рабочей области ближайшего монитора.
RectI keepVisible(const std::vector<MonitorArea>& monitors, RectI rect);

// Свёрнутая панель: язычок вплотную к ближайшему краю рабочей области. При равных расстояниях
// верх и низ важнее боков: у длинной панели в углу язычок остаётся там, где она стояла.
DockEdge nearestEdge(const MonitorArea& monitor, const RectI& rect);
// near — панель, из которой он получился, или сам язычок: середина вдоль края сохраняется.
RectI tabRect(const MonitorArea& monitor, const RectI& near, SizeI tabLogical, DockEdge edge);
// Панель, которая раскроется из перенесённого язычка: у того же края, с обычным отступом.
RectI panelFromTab(const MonitorArea& monitor, const RectI& tab, SizeI panelLogical, DockEdge edge);

// Всплывающая карточка рядом с панелью: раскрывается туда, где больше места.
// alignX — физическая координата X, к которой выравнивается левый край карточки.
RectI placeCard(const MonitorArea& monitor, const RectI& panel, SizeI cardPhysical, int alignX, int gapPhysical);

const MonitorArea* monitorAt(const std::vector<MonitorArea>& monitors, PointI p);  // ближайший
const MonitorArea* primaryMonitor(const std::vector<MonitorArea>& monitors);

}  // namespace sk
