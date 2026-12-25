#pragma once
#include <array>

#include "geometry.h"

namespace sk {

// Рамка вокруг записываемого: четыре полосы, в каждой — линия и плечи двух уголков. Всё в физических пикселях.
struct FrameMetrics {
    int line = 2;    // толщина линии
    int corner = 4;  // толщина уголка и самой полосы
    int arm = 22;    // длина плеча уголка
};

enum class FrameSide { Top, Bottom, Left, Right };

struct FrameStrip {
    RectI window;                // место на рабочем столе; пусто — полосы нет
    std::array<RectI, 3> parts;  // что закрашено, в координатах полосы: линия и два плеча; пустые пропускать
    bool overlaps = false;       // закрашенное лежит поверх источника
};
using FrameStrips = std::array<FrameStrip, 4>;  // порядок FrameSide

// Полосы стоят снаружи источника вплотную к нему; inside — внутри (записывается весь экран). Сторона,
// выходящая за bounds, прижимается внутрь. Верхняя и нижняя полосы занимают и углы.
FrameStrips frameStrips(const RectI& source, const RectI& bounds, const FrameMetrics& metrics, bool inside);

// bounds для рамки окна. Её полосы стоят под панелью задач, поэтому сторона окна, которая не заходит за
// рабочую область, прижимается к ней, а не к краю монитора: так видна рамка развёрнутого и пристыкованного.
RectI windowFrameBounds(const RectI& window, const RectI& monitor, const RectI& work);

}  // namespace sk
