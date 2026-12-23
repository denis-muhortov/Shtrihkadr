#pragma once
// Правка снимка без WinUI: пояснения, маски, обрезка, общая история пояснений и обрезки
// и условие экспорта после проверки.
#include <optional>
#include <string>
#include <vector>

#include "../../core/ink/ink_model.h"
#include "../../core/privacy/masks.h"

namespace sk {

class EditorModel {
public:
    EditorModel(MaskSet masks, GeometryKey geometry);

    SizeI size() const { return size_; }
    RectI bounds() const { return {0, 0, size_.w, size_.h}; }
    const InkDocument& ink() const { return ink_; }
    const std::vector<Mask>& masks() const { return masks_.draft(); }
    const Mask* mask(std::uint32_t id) const;
    const InkShape* shape(std::uint32_t id) const;
    std::optional<RectI> crop() const { return crop_; }

    // Пояснения. Каждое завершённое изменение — один шаг отмены.
    void beginStroke(InkTool tool, const InkStyle& style, PointF at) { ink_.begin(tool, style, at); }
    void extendStroke(PointF to, bool shift) { ink_.extend(to, shift); }
    void cancelStroke() { ink_.cancel(); }
    void commitStroke();
    std::uint32_t addText(const InkStyle& style, PointF at, std::wstring text);
    void setText(std::uint32_t id, std::wstring text);
    void setTextSize(std::uint32_t id, SizeI measured) { ink_.setTextSize(id, measured); }
    void erase(std::uint32_t id);
    void setStyle(std::uint32_t id, const InkStyle& style);
    void clearDrawings();
    bool beginTransform(std::uint32_t id);
    void moveBy(float dx, float dy) { ink_.moveBy(dx, dy); }
    void resizeTo(const RectF& bounds) { ink_.resizeTo(bounds); }
    void endTransform();
    void cancelTransform();

    // Маски меняются только явными действиями: отмена и очистка рисунков их не касаются.
    std::uint32_t addMask(MaskKind kind, RectI rect);
    void updateMask(std::uint32_t id, RectI rect);
    void setMaskKind(std::uint32_t id, MaskKind kind);
    void removeMask(std::uint32_t id);
    void removeAllMasks();
    std::optional<std::uint32_t> maskAt(PointI p) const { return masks_.hitTest(p); }
    MaskSet applyMasks() { return masks_.apply(); }
    std::uint64_t maskRevision() const { return maskRevision_; }

    void setCrop(std::optional<RectI> crop);

    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }
    void undo();
    void redo();

    bool unsaved() const { return changes_ != exported_; }
    std::uint64_t revision() const { return changes_; }  // растёт при любой правке
    void markExported(std::uint64_t revision) { exported_ = revision; }

private:
    struct Step {
        bool crop = false;
        std::optional<RectI> other;  // обрезка по другую сторону шага
    };
    void pushStep(Step step);
    void inkStepIfChanged(std::uint64_t before);

    SizeI size_;
    InkDocument ink_;
    MaskEditor masks_;
    std::optional<RectI> crop_;
    std::vector<Step> undo_, redo_;
    std::optional<std::uint64_t> transformStart_;
    std::uint64_t maskRevision_ = 0;
    std::uint64_t changes_ = 0;
    std::uint64_t exported_ = 0;
};

// Правило раздела 9: что нужно подтвердить, прежде чем снимок покинет память.
class ReviewGate {
public:
    explicit ReviewGate(ShotRule rule) : rule_(rule) {}

    ShotRule rule() const { return rule_; }
    bool required() const { return rule_ != ShotRule::ExportNow; }
    bool reviewed() const { return reviewed_; }
    bool nothingToHide() const { return nothing_; }

    bool canReview(const std::vector<Mask>& masks) const;
    bool canDeclareNothing(const std::vector<Mask>& masks) const;
    void setReviewed(bool on);
    void setNothingToHide(bool on);
    void masksChanged() { reviewed_ = nothing_ = false; }
    bool allows(const std::vector<Mask>& masks) const;

private:
    ShotRule rule_;
    bool reviewed_ = false;
    bool nothing_ = false;
};

bool hasPlate(const std::vector<Mask>& masks);

}  // namespace sk
