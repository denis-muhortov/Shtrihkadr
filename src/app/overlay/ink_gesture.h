#pragma once
// Жесты рисования без окна: штрих и фигура, выделение с переносом и изменением размера, ластик.
#include <cstdint>
#include <optional>

#include "../../core/geometry/region_editor.h"
#include "../../core/ink/ink_model.h"

namespace sk {

// Середина маркера рамки выделения в координатах источника.
PointF inkHandleCenter(const RectF& box, RegionHandle handle);
// Рамка после перетаскивания маркера на (dx, dy) от исходной.
RectF inkResized(const RectF& box, RegionHandle handle, float dx, float dy);

class InkGesture {
public:
    explicit InkGesture(InkDocument& document) : document_(document) {}

    // tool — инструмент жеста; reach — запас попадания и радиус маркеров в пикселях источника.
    void press(InkTool tool, const InkStyle& style, PointF at, float reach);
    void move(PointF to, bool shift);
    void release();
    void cancel();  // Esc: штрих не добавляется, перенос и размер возвращаются
    void reset();   // документ заменён
    bool active() const { return mode_ != Mode::Idle; }

    std::uint32_t selected() const { return selected_; }
    void select(std::uint32_t id) { selected_ = id; }
    const InkShape* selectedShape() const;
    // Маркер выделенного объекта под точкой; None — мимо маркеров.
    RegionHandle handleAt(PointF p, float radius) const;
    void validate();  // после отмены, очистки и удаления выделенного объекта может не быть

private:
    enum class Mode : std::uint8_t { Idle, Draw, Move, Resize, Erase };

    void pressSelect(PointF at, float reach);
    void eraseAlong(PointF from, PointF to);

    InkDocument& document_;
    Mode mode_ = Mode::Idle;
    std::uint32_t selected_ = 0;
    RegionHandle handle_ = RegionHandle::None;
    RectF before_;
    PointF start_, last_;
    std::uint64_t revision_ = 0;
    float reach_ = 6;
};

}  // namespace sk
