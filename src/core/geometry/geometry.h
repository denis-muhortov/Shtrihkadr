#pragma once
#include <algorithm>
#include <cstdint>

namespace sk {

struct PointI {
    int x = 0, y = 0;
    bool operator==(const PointI&) const = default;
};

struct SizeI {
    int w = 0, h = 0;
    bool empty() const { return w <= 0 || h <= 0; }
    bool operator==(const SizeI&) const = default;
};

// Полуоткрытый прямоугольник [x, x+w) × [y, y+h) в физических пикселях.
struct RectI {
    int x = 0, y = 0, w = 0, h = 0;

    int right() const { return x + w; }
    int bottom() const { return y + h; }
    bool empty() const { return w <= 0 || h <= 0; }
    SizeI size() const { return {w, h}; }
    PointI origin() const { return {x, y}; }
    bool contains(PointI p) const { return p.x >= x && p.y >= y && p.x < right() && p.y < bottom(); }
    bool contains(const RectI& r) const {
        return r.x >= x && r.y >= y && r.right() <= right() && r.bottom() <= bottom();
    }
    RectI offset(int dx, int dy) const { return {x + dx, y + dy, w, h}; }
    RectI inflate(int d) const { return {x - d, y - d, w + 2 * d, h + 2 * d}; }
    static RectI fromEdges(int l, int t, int r, int b) { return {l, t, r - l, b - t}; }
    bool operator==(const RectI&) const = default;
};

RectI intersect(const RectI& a, const RectI& b);  // пустой {0,0,0,0}, если не пересекаются
RectI fromPoints(PointI a, PointI b);             // нормализованный прямоугольник по двум углам

struct PointF {
    float x = 0, y = 0;
    bool operator==(const PointF&) const = default;
};
struct RectF {
    float x = 0, y = 0, w = 0, h = 0;
    float right() const { return x + w; }
    float bottom() const { return y + h; }
    bool operator==(const RectF&) const = default;
};

enum class Rotation : std::uint8_t { Deg0, Deg90, Deg180, Deg270 };

// Геометрия источника, от которой зависят координаты масок. Положение на рабочем столе сюда
// не входит: перемещение окна переносит маски вместе с ним.
struct GeometryKey {
    SizeI size;          // физические пиксели содержимого источника
    unsigned dpi = 96;
    Rotation rotation = Rotation::Deg0;
    // Только для области: при смене разрешения её размер прежний, а содержимое под ней уже другое.
    SizeI monitor{};
    bool operator==(const GeometryKey&) const = default;
};

enum class SizeProfile : std::uint8_t { Fit1080, Source };

// Кадр видео всегда чётный. content — место изображения внутри кадра; остальное нейтральное поле.
struct OutputLayout {
    SizeI frame;
    RectI content;
    bool operator==(const OutputLayout&) const = default;
};

// Fit1080: вписать в 1920×1080 или 1080×1920 для портретного кадра, пропорции сохранить,
// маленький источник не увеличивать. Source: исходный размер. Нечётная сторона дополняется
// нейтральным полем в 1 пиксель справа или снизу, content при этом остаётся нечётным.
OutputLayout computeOutput(SizeI source, SizeProfile profile);

// Вписать изменившийся источник в уже выбранный кадр по центру, не увеличивая.
RectI fitInside(SizeI source, SizeI frame);

// Логические пиксели <-> физические. Округление к ближайшему.
int toPhysical(double logical, unsigned dpi);
double toLogical(int physical, unsigned dpi);

}  // namespace sk
