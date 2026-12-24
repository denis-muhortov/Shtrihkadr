#include "pch.h"
#include "editor_gesture.h"

#include <algorithm>
#include <cmath>

namespace sk {
namespace {

constexpr int kMinMask = 4;

PointI pointI(PointF p) { return {static_cast<int>(std::lround(p.x)), static_cast<int>(std::lround(p.y))}; }

RectI rectI(const RectF& r) {
    const int left = static_cast<int>(std::floor(r.x)), top = static_cast<int>(std::floor(r.y));
    return RectI::fromEdges(left, top, static_cast<int>(std::ceil(r.right())), static_cast<int>(std::ceil(r.bottom())));
}

RectF rectF(const RectI& r) {
    return {static_cast<float>(r.x), static_cast<float>(r.y), static_cast<float>(r.w), static_cast<float>(r.h)};
}

bool isHandle(RegionHandle h) {
    return h != RegionHandle::None && h != RegionHandle::Move && h != RegionHandle::New;
}

}  // namespace

bool isMaskTool(EditorTool tool) {
    return tool == EditorTool::Plate || tool == EditorTool::Blur || tool == EditorTool::Pixelate;
}

MaskKind maskKindOf(EditorTool tool) {
    if (tool == EditorTool::Blur) return MaskKind::Blur;
    return tool == EditorTool::Pixelate ? MaskKind::Pixelate : MaskKind::Plate;
}

EditorTool toolOf(MaskKind kind) {
    if (kind == MaskKind::Blur) return EditorTool::Blur;
    return kind == MaskKind::Pixelate ? EditorTool::Pixelate : EditorTool::Plate;
}

InkTool inkToolOf(EditorTool tool) {
    switch (tool) {
    case EditorTool::Pen: return InkTool::Pen;
    case EditorTool::Marker: return InkTool::Marker;
    case EditorTool::Line: return InkTool::Line;
    case EditorTool::Arrow: return InkTool::Arrow;
    case EditorTool::Rectangle: return InkTool::Rectangle;
    case EditorTool::Ellipse: return InkTool::Ellipse;
    case EditorTool::Text: return InkTool::Text;
    default: return InkTool::Cursor;
    }
}

void EditorGesture::setTool(EditorTool tool) {
    cancel();
    tool_ = tool;
    syncCrop();
    if (tool != EditorTool::Select) {
        shape_ = 0;
        if (!isMaskTool(tool)) mask_ = 0;
    }
}

void EditorGesture::selectMask(std::uint32_t id) {
    mask_ = id;
    shape_ = 0;
}

void EditorGesture::selectShape(std::uint32_t id) {
    shape_ = id;
    mask_ = 0;
}

void EditorGesture::validateSelection() {
    if (mask_ != 0 && !model_.mask(mask_)) mask_ = 0;
    if (shape_ != 0 && !model_.shape(shape_)) shape_ = 0;
}

std::optional<RectI> EditorGesture::selectionRect() const {
    if (const Mask* m = model_.mask(mask_)) return m->rect;
    if (const InkShape* s = model_.shape(shape_)) return rectI(shapeBounds(*s));
    return std::nullopt;
}

RectI EditorGesture::virtualBounds(const RectI& r) const { return r.offset(model_.size().w, model_.size().h); }

bool EditorGesture::grabSelection(PointI p, int reach) {
    if (const Mask* m = model_.mask(mask_)) {
        region_.emplace(model_.size(), m->rect);
        if (!isHandle(region_->hitTest(p, reach))) return false;
        maskBefore_ = m->rect;
        region_->beginDrag(p, reach);
        mode_ = Mode::EditMask;
        return true;
    }
    if (const auto r = selectionRect(); r && shape_ != 0) {
        const SizeI space{model_.size().w * 3, model_.size().h * 3};
        const PointI at{p.x + model_.size().w, p.y + model_.size().h};
        region_.emplace(space, virtualBounds(*r));
        if (!isHandle(region_->hitTest(at, reach)) || !model_.beginTransform(shape_)) return false;
        region_->beginDrag(at, reach);
        mode_ = Mode::ResizeShape;
        return true;
    }
    return false;
}

void EditorGesture::press(PointF p, int reach, bool shift) {
    release(last_, shift);  // потерянное отпускание кнопки завершает прежний жест на его месте
    last_ = p;
    reach_ = reach;
    const PointI at = pointI(p);
    if (tool_ == EditorTool::Crop) {
        region_.emplace(model_.size(), cropDraft_);
        region_->beginDrag(at, reach);
        mode_ = Mode::Crop;
        return;
    }
    if (tool_ == EditorTool::Eraser) {
        mode_ = Mode::Erase;
        eraseAt(p, reach);
        return;
    }
    if (tool_ == EditorTool::Select || isMaskTool(tool_)) {
        if (grabSelection(at, reach)) return;
        if (const auto hit = model_.maskAt(at)) {
            selectMask(*hit);
            maskBefore_ = model_.mask(*hit)->rect;
            region_.emplace(model_.size(), *maskBefore_);
            region_->beginDrag(at, 0);
            mode_ = Mode::EditMask;
            return;
        }
        clearSelection();
        if (isMaskTool(tool_)) {
            region_.emplace(model_.size());
            region_->beginDrag(at, reach);
            mode_ = Mode::NewMask;
            return;
        }
        if (const auto hit = model_.ink().hitTest(p, static_cast<float>(reach))) {
            shape_ = *hit;
            if (model_.beginTransform(shape_)) mode_ = Mode::MoveShape;
        }
        return;
    }
    if (tool_ == EditorTool::Text) return;  // ввод подписи открывает интерфейс
    model_.beginStroke(inkToolOf(tool_), style_, p);
    mode_ = Mode::Stroke;
}

void EditorGesture::drag(PointF p, bool shift) {
    const PointI at = pointI(p);
    switch (mode_) {
    case Mode::Stroke:
        model_.extendStroke(p, shift);
        break;
    case Mode::MoveShape:
        model_.moveBy(p.x - last_.x, p.y - last_.y);
        break;
    case Mode::ResizeShape:
        region_->dragTo({at.x + model_.size().w, at.y + model_.size().h});
        if (region_->rect())
            model_.resizeTo(rectF(region_->rect()->offset(-model_.size().w, -model_.size().h)));
        break;
    case Mode::EditMask:
        region_->dragTo(at);
        if (region_->rect() && !region_->rect()->empty()) model_.updateMask(mask_, *region_->rect());
        break;
    case Mode::NewMask:
    case Mode::Crop:
        region_->dragTo(at);
        if (mode_ == Mode::Crop) cropDraft_ = region_->rect();
        break;
    case Mode::Erase:
        eraseAt(p, reach_);
        break;
    case Mode::None:
        break;
    }
    last_ = p;
}

void EditorGesture::release(PointF p, bool shift) {
    if (mode_ == Mode::None) return;
    drag(p, shift);
    switch (mode_) {
    case Mode::Stroke:
        model_.commitStroke();
        break;
    case Mode::MoveShape:
    case Mode::ResizeShape:
        model_.endTransform();
        break;
    case Mode::NewMask: {
        const auto r = region_->rect();
        if (r && r->w >= kMinMask && r->h >= kMinMask) mask_ = model_.addMask(maskKindOf(tool_), *r);
        break;
    }
    case Mode::Crop:
        if (cropDraft_ && !region_->canConfirm()) syncCrop();  // щелчок мимо не заводит пустую рамку
        break;
    default:
        break;
    }
    mode_ = Mode::None;
    region_.reset();
}

bool EditorGesture::cancel() {
    const Mode mode = std::exchange(mode_, Mode::None);
    region_.reset();
    switch (mode) {
    case Mode::Stroke: model_.cancelStroke(); return true;
    case Mode::MoveShape:
    case Mode::ResizeShape: model_.cancelTransform(); return true;
    case Mode::EditMask:
        if (maskBefore_) model_.updateMask(mask_, *maskBefore_);
        return true;
    case Mode::NewMask: return true;
    case Mode::Crop: syncCrop(); return true;
    case Mode::Erase: return true;
    case Mode::None: break;
    }
    return false;
}

void EditorGesture::eraseAt(PointF p, int reach) {
    if (const auto hit = model_.ink().hitTest(p, static_cast<float>(reach))) model_.erase(*hit);
}

bool EditorGesture::removeSelected() {
    cancel();
    if (model_.mask(mask_)) model_.removeMask(mask_);
    else if (model_.shape(shape_)) model_.erase(shape_);
    else return false;
    clearSelection();
    return true;
}

bool EditorGesture::nudge(int dx, int dy, bool resize) {
    if (mode_ != Mode::None) return false;
    // Рамка остаётся внутри снимка; side — меньшая сторона при изменении размера.
    const auto moved = [this, dx, dy, resize](RectI r, int side) {
        const SizeI size = model_.size();
        if (resize) {
            r.w = std::clamp(r.w + dx, side, std::max(side, size.w - r.x));
            r.h = std::clamp(r.h + dy, side, std::max(side, size.h - r.y));
        } else {
            r.x = std::clamp(r.x + dx, 0, std::max(0, size.w - r.w));
            r.y = std::clamp(r.y + dy, 0, std::max(0, size.h - r.h));
        }
        return r;
    };
    if (tool_ == EditorTool::Crop) {
        if (!cropDraft_) return false;
        cropDraft_ = moved(*cropDraft_, RegionEditor::kMinSide);
        return true;
    }
    if (const Mask* m = model_.mask(mask_)) {
        model_.updateMask(mask_, moved(m->rect, 1));
        return true;
    }
    const InkShape* s = model_.shape(shape_);
    if (!s) return false;
    RectF box = shapeBounds(*s);
    if (!model_.beginTransform(shape_)) return false;
    if (resize) {
        box.w = std::max(1.0f, box.w + static_cast<float>(dx));
        box.h = std::max(1.0f, box.h + static_cast<float>(dy));
        model_.resizeTo(box);
    } else {
        model_.moveBy(static_cast<float>(dx), static_cast<float>(dy));
    }
    model_.endTransform();
    return true;
}

bool EditorGesture::startCrop(const RectI& visible) {
    if (tool_ != EditorTool::Crop || cropDraft_ || mode_ != Mode::None) return false;
    const int dx = visible.w / 10, dy = visible.h / 10;  // поля, чтобы рамку было видно
    cropDraft_ = RectI{visible.x + dx, visible.y + dy, visible.w - 2 * dx, visible.h - 2 * dy};
    return true;
}

std::optional<RectI> EditorGesture::maskDraft() const {
    return mode_ == Mode::NewMask && region_ ? region_->rect() : std::nullopt;
}

void EditorGesture::applyCrop() {
    cancel();
    model_.setCrop(cropDraft_);
    syncCrop();
}

void EditorGesture::resetCrop() {
    cancel();
    model_.setCrop(std::nullopt);
    syncCrop();
}

}  // namespace sk
