#include "pch.h"
#include "editor_surface.h"

#include <algorithm>

#include "editor_overlay.h"

namespace sk {
namespace {

namespace muxc = winrt::Microsoft::UI::Xaml::Controls;
namespace muxs = winrt::Microsoft::UI::Xaml::Shapes;

RectF rectF(const RectI& r) {
    return {static_cast<float>(r.x), static_cast<float>(r.y), static_cast<float>(r.w), static_cast<float>(r.h)};
}

// Растр показывает слои такими, какими их отдали на расчёт: пока новый не пришёл, рамки ведут.
void addDraftFill(muxc::Canvas const& screen, const RectF& r, MaskKind kind) {
    muxs::Rectangle fill;
    fill.Width(std::max(0.0f, r.w));
    fill.Height(std::max(0.0f, r.h));
    fill.Fill(argbBrush(kPlateColor, kind == MaskKind::Plate ? 1.0f : 0.35f));
    muxc::Canvas::SetLeft(fill, r.x);
    muxc::Canvas::SetTop(fill, r.y);
    screen.Children().Append(fill);
}

}  // namespace

std::shared_ptr<EditorSurface> EditorSurface::create(std::wstring_view automationId, std::wstring_view name) {
    auto surface = std::shared_ptr<EditorSurface>(new EditorSurface());
    surface->build(automationId, name);
    surface->connect();
    return surface;
}

void EditorSurface::build(std::wstring_view automationId, std::wstring_view name) {
    const auto weak = weak_from_this();
    CanvasEvents handlers;
    handlers.press = [weak](PointF p, bool shift) {
        const auto self = weak.lock();
        if (!self || !self->loaded()) return;
        if (self->events.pressed) self->events.pressed();  // и при экспорте: пользователь выбрал холст
        if (self->locked_) return;
        if (self->tool() == EditorTool::Text) {
            if (self->events.textRequested) self->events.textRequested(p);
            return;
        }
        self->gesture_->press(p, self->canvas_->reach(), shift);
        self->update();
    };
    handlers.drag = [weak](PointF p, bool shift) {
        const auto self = weak.lock();
        if (!self || !self->loaded() || self->locked_ || !self->gesture_->active()) return;
        self->gesture_->drag(p, shift);
        self->update();
    };
    handlers.release = [weak](PointF p, bool shift) {
        const auto self = weak.lock();
        if (!self || !self->loaded() || !self->gesture_->active()) return;
        self->gesture_->release(p, shift);
        self->update();
    };
    handlers.doubleTap = [weak](PointF p) {
        const auto self = weak.lock();
        if (!self || !self->loaded() || self->locked_ || self->tool() != EditorTool::Select) return;
        const auto hit = self->model_->ink().hitTest(p, static_cast<float>(self->canvas_->reach()));
        if (!hit) return;
        const InkShape* shape = self->model_->shape(*hit);
        if (shape && shape->tool == InkTool::Text && self->events.textEdit) self->events.textEdit(*hit);
    };
    handlers.viewChanged = [weak] {
        const auto self = weak.lock();
        if (!self) return;
        self->repaint();
        if (self->events.viewChanged) self->events.viewChanged();
    };
    canvas_ = EditorCanvas::create(automationId, name, std::move(handlers));
}

void EditorSurface::connect() {
    renderer_ = PreviewRenderer::create([weak = weak_from_this()](const RenderRequest& job, RenderOutcome outcome) {
        if (const auto self = weak.lock()) self->rendered(job, std::move(outcome));
    });
}

void EditorSurface::load(std::shared_ptr<const Image> source, MaskSet masks, GeometryKey geometry, EditorTool initial) {
    unload();
    source_ = std::move(source);
    geometry.size = source_->size;
    model_ = std::make_unique<EditorModel>(std::move(masks), geometry);
    gesture_ = std::make_unique<EditorGesture>(*model_);
    canvas_->setImageSize(source_->size);
    setTool(initial);
}

void EditorSurface::unload() {
    renderer_->reset();
    gesture_.reset();
    model_.reset();
    source_.reset();
    result_.reset();
    wantInk_.clear();
    bakedInk_.clear();
    wantMasks_.clear();
    bakedMasks_.clear();
    error_.reset();
    requested_ = showSource_ = locked_ = false;
    canvas_->clearImage();
}

void EditorSurface::setTool(EditorTool tool) {
    if (!gesture_) return;
    gesture_->setTool(tool);
    canvas_->setCrosshair(tool != EditorTool::Select);
    update();
}

void EditorSurface::update() {
    if (!loaded()) return;
    gesture_->validateSelection();
    requestPreview();
    repaint();
    if (events.changed) events.changed();
}

void EditorSurface::requestPreview() {
    const auto& shapes = model_->ink().shapes();
    const auto& masks = model_->masks();
    if (requested_ && shapes == wantInk_ && masks == wantMasks_) return;
    wantInk_ = shapes;
    wantMasks_ = masks;
    requested_ = true;
    if (shapes.empty() && masks.empty()) {
        renderer_->reset();  // накладывать нечего: результат и есть снимок
        error_.reset();
        result_ = source_;
        bakedInk_.clear();
        bakedMasks_.clear();
        present();
        return;
    }
    renderer_->request(request({}));
}

void EditorSurface::rendered(const RenderRequest& job, RenderOutcome outcome) {
    if (!loaded()) return;
    if (outcome.image) {
        result_ = std::move(outcome.image);
        bakedInk_ = job.ink;
        bakedMasks_ = job.masks;
        error_.reset();
        present();
    } else {
        error_ = outcome.error;
    }
    repaint();
    if (events.changed) events.changed();
}

void EditorSurface::present() {
    const auto& image = showSource_ ? source_ : result_;
    if (image) canvas_->setBitmap(*image);
    else canvas_->hideImage();
}

void EditorSurface::setShowSource(bool on) {
    if (on == showSource_ || !loaded()) return;
    showSource_ = on;
    present();
    update();
}

void EditorSurface::retry() {
    if (!loaded()) return;
    error_.reset();
    requested_ = false;  // тот же набор слоёв считается заново
    update();
}

bool EditorSurface::upToDate() const {
    return loaded() && !error_ && result_ && bakedInk_ == model_->ink().shapes() && bakedMasks_ == model_->masks();
}

RenderRequest EditorSurface::request(RectI crop) const {
    return {source_, model_->ink().shapes(), model_->masks(), crop};
}

bool EditorSurface::baked(const InkShape& shape) const {
    return std::find(bakedInk_.begin(), bakedInk_.end(), shape) != bakedInk_.end();
}

void EditorSurface::repaint() {
    const auto world = canvas_->world();
    const auto screen = canvas_->screen();
    world.Children().Clear();
    screen.Children().Clear();
    if (!loaded()) return;
    if (!showSource_) {
        for (const InkShape& shape : model_->ink().shapes())
            if (!baked(shape)) addInkPreview(world, shape);
        if (const auto& live = model_->ink().live()) addInkPreview(world, *live);
    }
    for (const Mask& mask : model_->masks()) {
        const RectF frame = canvas_->toScreen(rectF(mask.rect));
        addFrame(screen, frame, mask.id == gesture_->selectedMask());
    }
    if (const auto draft = gesture_->maskDraft()) {
        const RectF frame = canvas_->toScreen(rectF(*draft));
        addDraftFill(screen, frame, maskKindOf(gesture_->tool()));
        addFrame(screen, frame, false);
    }
    if (const InkShape* selected = model_->shape(gesture_->selectedShape()))
        addFrame(screen, canvas_->toScreen(shapeBounds(*selected)), true);

    const bool cropping = gesture_->tool() == EditorTool::Crop;
    const auto crop = cropping ? gesture_->cropDraft() : model_->crop();
    if (crop && !crop->empty())
        addCropShade(screen, canvas_->toScreen(rectF(model_->bounds())), canvas_->toScreen(rectF(*crop)), cropping);
}

}  // namespace sk
