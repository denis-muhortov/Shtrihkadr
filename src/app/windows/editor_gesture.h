#pragma once
// Инструменты редактора поверх EditorModel. Координаты — физические пиксели картинки, без WinUI.
#include "../../core/geometry/region_editor.h"
#include "editor_model.h"

namespace sk {

enum class EditorTool : std::uint8_t {
    Pen, Marker, Line, Arrow, Rectangle, Ellipse, Text, Select, Eraser, Crop, Plate, Blur, Pixelate,
};
bool isMaskTool(EditorTool tool);
MaskKind maskKindOf(EditorTool tool);
EditorTool toolOf(MaskKind kind);
InkTool inkToolOf(EditorTool tool);  // Cursor для масок и обрезки

class EditorGesture {
public:
    explicit EditorGesture(EditorModel& model) : model_(model) {}

    EditorTool tool() const { return tool_; }
    void setTool(EditorTool tool);
    void setStyle(const InkStyle& style) { style_ = style; }

    // reach — радиус захвата в пикселях картинки: зависит от масштаба холста.
    void press(PointF p, int reach, bool shift);
    void drag(PointF p, bool shift);
    void release(PointF p, bool shift);
    bool cancel();  // true, если было что отменить
    bool active() const { return mode_ != Mode::None; }

    std::uint32_t selectedMask() const { return mask_; }
    std::uint32_t selectedShape() const { return shape_; }
    void selectMask(std::uint32_t id);
    void selectShape(std::uint32_t id);
    void clearSelection() { mask_ = shape_ = 0; }
    void validateSelection();  // объект мог исчезнуть после отмены или удаления
    std::optional<RectI> selectionRect() const;
    bool removeSelected();
    bool nudge(int dx, int dy, bool resize);  // выбранный объект, а у «Обрезки» — её рамку
    bool startCrop(const RectI& visible);     // начальная рамка для клавиатуры; false — она уже есть или не нужна

    std::optional<RectI> maskDraft() const;  // плашка, которую сейчас обводят
    std::optional<RectI> cropDraft() const { return cropDraft_; }
    bool cropPending() const { return cropDraft_ != model_.crop(); }
    void applyCrop();
    void resetCrop();
    void syncCrop() { cropDraft_ = model_.crop(); }

private:
    enum class Mode : std::uint8_t { None, Stroke, MoveShape, ResizeShape, EditMask, NewMask, Crop, Erase };

    bool grabSelection(PointI p, int reach);
    void eraseAt(PointF p, int reach);
    RectI virtualBounds(const RectI& r) const;  // рамка объекта может выходить за картинку

    EditorModel& model_;
    EditorTool tool_ = EditorTool::Select;
    InkStyle style_;
    Mode mode_ = Mode::None;
    std::uint32_t mask_ = 0;
    std::uint32_t shape_ = 0;
    std::optional<RegionEditor> region_;
    std::optional<RectI> cropDraft_;
    std::optional<RectI> maskBefore_;
    std::optional<std::uint32_t> pendingText_;
    PointF last_{};
    int reach_ = 8;
};

}  // namespace sk
