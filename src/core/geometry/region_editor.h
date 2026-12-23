#pragma once
#include <optional>

#include "geometry.h"

namespace sk {

enum class RegionHandle : std::uint8_t {
    None, Move, New,
    TopLeft, Top, TopRight, Right, BottomRight, Bottom, BottomLeft, Left,
};
enum class RegionAspect : std::uint8_t { Free, Wide16x9, Classic4x3, Square };

// Логика выделения области в пределах одного монитора. Координаты — физические пиксели
// относительно левого верхнего угла монитора. Рамка никогда не выходит за bounds.
class RegionEditor {
public:
    static constexpr int kMinSide = 8;  // меньшее выделение считается пустым и не подтверждается

    explicit RegionEditor(SizeI bounds, std::optional<RectI> initial = std::nullopt);

    const std::optional<RectI>& rect() const { return rect_; }
    bool canConfirm() const;

    RegionHandle hitTest(PointI p, int handleRadius) const;
    static PointI handleCenter(const RectI& r, RegionHandle h);

    void beginDrag(PointI p, int handleRadius);  // за пределами рамки начинает новое выделение
    void dragTo(PointI p);
    void endDrag();
    bool dragging() const { return active_ != RegionHandle::None; }
    void cancelDrag();  // Esc: вернуть рамку, какой она была до beginDrag

    void nudge(int dx, int dy);               // стрелки: сдвиг рамки с остановкой у края
    bool setSize(SizeI size);                 // ручной ввод; false, если размер не помещается
    void setAspect(RegionAspect aspect);      // подгоняет текущую рамку внутрь bounds
    RegionAspect aspect() const { return aspect_; }

    // true, если последнее действие упёрлось в край монитора (показать подсказку).
    bool hitEdge() const { return hitEdge_; }

private:
    RectI applyAspect(PointI anchor, PointI p, RegionHandle h);

    SizeI bounds_;
    std::optional<RectI> rect_;
    std::optional<RectI> beforeDrag_;
    RegionHandle active_ = RegionHandle::None;
    PointI start_{};
    RegionAspect aspect_ = RegionAspect::Free;
    bool hitEdge_ = false;
};

}  // namespace sk
