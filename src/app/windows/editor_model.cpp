#include "pch.h"
#include "editor_model.h"

#include <algorithm>

namespace sk {

EditorModel::EditorModel(MaskSet masks, GeometryKey geometry)
    : size_(geometry.size), masks_(std::move(masks), geometry) {}

const Mask* EditorModel::mask(std::uint32_t id) const {
    const auto& all = masks_.draft();
    const auto it = std::find_if(all.begin(), all.end(), [id](const Mask& m) { return m.id == id; });
    return it == all.end() ? nullptr : &*it;
}

const InkShape* EditorModel::shape(std::uint32_t id) const {
    const auto& all = ink_.shapes();
    const auto it = std::find_if(all.begin(), all.end(), [id](const InkShape& s) { return s.id == id; });
    return it == all.end() ? nullptr : &*it;
}

void EditorModel::pushStep(Step step) {
    undo_.push_back(std::move(step));
    if (undo_.size() > InkDocument::kHistoryLimit) undo_.erase(undo_.begin());
    redo_.clear();
    ++changes_;
}

void EditorModel::inkStepIfChanged(std::uint64_t before) {
    if (ink_.revision() != before) pushStep({});
}

void EditorModel::commitStroke() {
    if (ink_.commit()) pushStep({});
}

std::uint32_t EditorModel::addText(const InkStyle& style, PointF at, std::wstring text) {
    const std::uint32_t id = ink_.addText(style, at, std::move(text));
    if (id != 0) pushStep({});
    return id;
}

void EditorModel::setText(std::uint32_t id, std::wstring text) {
    const auto before = ink_.revision();
    ink_.setText(id, std::move(text));
    inkStepIfChanged(before);
}

void EditorModel::erase(std::uint32_t id) {
    if (ink_.erase(id)) pushStep({});
}

void EditorModel::setStyle(std::uint32_t id, const InkStyle& style) {
    const auto before = ink_.revision();
    ink_.setStyle(id, style);
    inkStepIfChanged(before);
}

void EditorModel::clearDrawings() {
    ink_.cancel();
    const auto before = ink_.revision();
    ink_.clear();
    inkStepIfChanged(before);
}

bool EditorModel::beginTransform(std::uint32_t id) {
    endTransform();
    if (!ink_.beginTransform(id)) return false;
    transformStart_ = ink_.revision();
    return true;
}

void EditorModel::endTransform() {
    if (!transformStart_) return;
    const auto before = *transformStart_;
    transformStart_.reset();
    ink_.endTransform();
    inkStepIfChanged(before);
}

void EditorModel::cancelTransform() {
    if (!transformStart_) return;
    const bool moved = ink_.revision() != *transformStart_;
    transformStart_.reset();
    ink_.endTransform();
    if (!moved) return;
    ink_.undo();
    redo_.clear();  // повтор отменённого жеста в документе уже сброшен
}

std::uint32_t EditorModel::addMask(MaskKind kind, RectI rect) {
    const std::uint32_t id = masks_.add(kind, rect);
    if (id != 0) {
        ++maskRevision_;
        ++changes_;
    }
    return id;
}

void EditorModel::updateMask(std::uint32_t id, RectI rect) {
    const Mask* current = mask(id);
    if (!current || current->rect == rect || !masks_.update(id, rect)) return;
    ++maskRevision_;
    ++changes_;
}

void EditorModel::setMaskKind(std::uint32_t id, MaskKind kind) {
    const Mask* current = mask(id);
    if (!current || current->kind == kind || !masks_.setKind(id, kind)) return;
    ++maskRevision_;
    ++changes_;
}

void EditorModel::removeMask(std::uint32_t id) {
    if (!masks_.remove(id)) return;
    ++maskRevision_;
    ++changes_;
}

void EditorModel::removeAllMasks() {
    if (masks_.draft().empty()) return;
    masks_.removeAll();
    ++maskRevision_;
    ++changes_;
}

void EditorModel::setCrop(std::optional<RectI> crop) {
    if (crop) {
        const RectI cut = intersect(*crop, bounds());
        if (cut.empty() || cut == bounds()) crop.reset();
        else crop = cut;
    }
    if (crop == crop_) return;
    pushStep({true, crop_});
    crop_ = crop;
}

void EditorModel::undo() {
    endTransform();
    ink_.cancel();
    if (undo_.empty()) return;
    Step step = std::move(undo_.back());
    undo_.pop_back();
    if (step.crop) std::swap(step.other, crop_);
    else ink_.undo();
    redo_.push_back(std::move(step));
    ++changes_;
}

void EditorModel::redo() {
    endTransform();
    ink_.cancel();
    if (redo_.empty()) return;
    Step step = std::move(redo_.back());
    redo_.pop_back();
    if (step.crop) std::swap(step.other, crop_);
    else ink_.redo();
    undo_.push_back(std::move(step));
    ++changes_;
}

bool hasPlate(const std::vector<Mask>& masks) {
    return std::any_of(masks.begin(), masks.end(), [](const Mask& m) { return m.kind == MaskKind::Plate; });
}

bool ReviewGate::canReview(const std::vector<Mask>& masks) const {
    // Без надёжной привязки «Проверено» имеет смысл только после хотя бы одной плашки.
    return rule_ == ShotRule::ReviewWithMasks || (rule_ == ShotRule::ReviewFromScratch && hasPlate(masks));
}

bool ReviewGate::canDeclareNothing(const std::vector<Mask>& masks) const {
    return rule_ == ShotRule::ReviewFromScratch && !hasPlate(masks);
}

void ReviewGate::setReviewed(bool on) {
    reviewed_ = on;
    if (on) nothing_ = false;
}

void ReviewGate::setNothingToHide(bool on) {
    nothing_ = on;
    if (on) reviewed_ = false;
}

bool ReviewGate::allows(const std::vector<Mask>& masks) const {
    if (!required()) return true;
    return (reviewed_ && canReview(masks)) || (nothing_ && canDeclareNothing(masks));
}

}  // namespace sk
