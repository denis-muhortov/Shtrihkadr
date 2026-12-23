#include "pch.h"
#include "editor_canvas.h"

#include <algorithm>
#include <cmath>

#include "../controls/ui_kit.h"

namespace sk {
namespace {

namespace mux = winrt::Microsoft::UI::Xaml;
namespace muxc = winrt::Microsoft::UI::Xaml::Controls;
namespace muxi = winrt::Microsoft::UI::Xaml::Input;
using winrt::Windows::System::VirtualKeyModifiers;

constexpr double kMargin = 12;  // поле, чтобы маркеры у края оставались доступны
constexpr double kSteps[] = {0.25, 0.5, 0.75, 1.0, 1.5, 2.0, 3.0, 4.0};
constexpr int kWheelNotch = 120;

bool held(VirtualKeyModifiers modifiers, VirtualKeyModifiers key) { return (modifiers & key) == key; }

double clampOffset(double offset, double view, double content) {
    if (content <= view - 2 * kMargin) return (view - content) / 2;
    return std::clamp(offset, view - content - kMargin, kMargin);
}

}  // namespace

std::shared_ptr<EditorCanvas> EditorCanvas::create(std::wstring_view automationId, std::wstring_view name,
                                                   CanvasEvents events) {
    auto canvas = std::shared_ptr<EditorCanvas>(new EditorCanvas(std::move(events)));
    canvas->build(automationId, name);
    canvas->listen();
    return canvas;
}

void EditorCanvas::build(std::wstring_view automationId, std::wstring_view name) {
    root_ = muxc::ContentControl();
    view_ = muxc::Grid();
    world_ = muxc::Canvas();
    shapes_ = muxc::Canvas();
    screen_ = muxc::Canvas();
    floating_ = muxc::Canvas();
    image_ = muxc::Image();
    transform_ = mux::Media::CompositeTransform();

    image_.Stretch(mux::Media::Stretch::Fill);
    world_.RenderTransform(transform_);
    world_.Children().Append(image_);
    world_.Children().Append(shapes_);
    world_.IsHitTestVisible(false);
    screen_.IsHitTestVisible(false);
    for (const auto& layer : {world_, screen_, floating_}) view_.Children().Append(layer);

    root_.HorizontalContentAlignment(mux::HorizontalAlignment::Stretch);
    root_.VerticalContentAlignment(mux::VerticalAlignment::Stretch);
    root_.IsTabStop(true);
    root_.UseSystemFocusVisuals(true);
    root_.Content(view_);
    mux::Automation::AutomationProperties::SetAutomationId(root_, winrt::hstring{automationId});
    mux::Automation::AutomationProperties::SetName(root_, winrt::hstring{name});
}

void EditorCanvas::listen() {
    const auto weak = weak_from_this();
    view_.Loaded([weak](auto&&, auto&&) {
        if (const auto self = weak.lock()) {
            self->refreshTheme();
            self->layout();
        }
    });
    view_.SizeChanged([weak](auto&&, mux::SizeChangedEventArgs const& args) {
        const auto self = weak.lock();
        if (!self) return;
        mux::Media::RectangleGeometry clip;
        clip.Rect({0, 0, args.NewSize().Width, args.NewSize().Height});
        self->view_.Clip(clip);
        self->layout();
    });
    view_.PointerEntered([weak](auto&&, auto&&) { if (const auto self = weak.lock()) self->over_ = true; });
    view_.PointerExited([weak](auto&&, auto&&) { if (const auto self = weak.lock()) self->over_ = false; });
    view_.PointerPressed([weak](auto&&, muxi::PointerRoutedEventArgs const& args) {
        const auto self = weak.lock();
        if (!self || self->size_.empty()) return;
        const auto point = args.GetCurrentPoint(self->view_);
        const auto buttons = point.Properties();
        const bool space = (GetKeyState(VK_SPACE) & 0x8000) != 0;
        const PointF at{point.Position().X, point.Position().Y};
        const bool pan = buttons.IsMiddleButtonPressed() || (buttons.IsLeftButtonPressed() && space);
        if (!pan && !buttons.IsLeftButtonPressed()) return;
        self->root_.Focus(mux::FocusState::Pointer);
        self->view_.CapturePointer(args.Pointer());
        args.Handled(true);
        self->last_ = at;
        self->panning_ = pan;
        self->dragging_ = !pan;
        if (!pan && self->events_.press)
            self->events_.press(self->toImage(at), held(args.KeyModifiers(), VirtualKeyModifiers::Shift));
    });
    view_.PointerMoved([weak](auto&&, muxi::PointerRoutedEventArgs const& args) {
        const auto self = weak.lock();
        if (!self || (!self->panning_ && !self->dragging_)) return;
        const auto position = args.GetCurrentPoint(self->view_).Position();
        const PointF at{position.X, position.Y};
        if (self->panning_) {
            self->offsetX_ += at.x - self->last_.x;
            self->offsetY_ += at.y - self->last_.y;
            self->last_ = at;
            self->layout();
            return;
        }
        self->last_ = at;
        if (self->events_.drag)
            self->events_.drag(self->toImage(at), held(args.KeyModifiers(), VirtualKeyModifiers::Shift));
    });
    const auto finish = [](EditorCanvas& self, bool shift) {
        const bool drawing = std::exchange(self.dragging_, false);
        self.panning_ = false;
        if (drawing && self.events_.release) self.events_.release(self.toImage(self.last_), shift);
    };
    view_.PointerReleased([weak, finish](auto&&, muxi::PointerRoutedEventArgs const& args) {
        const auto self = weak.lock();
        if (!self) return;
        if (self->dragging_) {
            const auto position = args.GetCurrentPoint(self->view_).Position();
            self->last_ = {position.X, position.Y};
        }
        finish(*self, held(args.KeyModifiers(), VirtualKeyModifiers::Shift));
        self->view_.ReleasePointerCapture(args.Pointer());
    });
    view_.PointerCaptureLost([weak, finish](auto&&, auto&&) {
        if (const auto self = weak.lock()) finish(*self, false);
    });
    view_.PointerWheelChanged([weak](auto&&, muxi::PointerRoutedEventArgs const& args) {
        const auto self = weak.lock();
        if (!self || self->size_.empty()) return;
        const auto point = args.GetCurrentPoint(self->view_);
        const int delta = point.Properties().MouseWheelDelta();
        args.Handled(true);
        if (held(args.KeyModifiers(), VirtualKeyModifiers::Control)) {
            self->wheel_ += delta;  // точные тачпады присылают дробные щелчки
            if (std::abs(self->wheel_) < kWheelNotch) return;
            const bool closer = self->wheel_ > 0;
            self->wheel_ = 0;
            self->step(closer, {point.Position().X, point.Position().Y});
            return;
        }
        const double shift = delta / 2.0;
        if (point.Properties().IsHorizontalMouseWheel()) self->offsetX_ -= shift;
        else if (held(args.KeyModifiers(), VirtualKeyModifiers::Shift)) self->offsetX_ += shift;
        else self->offsetY_ += shift;
        self->layout();
    });
    view_.DoubleTapped([weak](auto&&, muxi::DoubleTappedRoutedEventArgs const& args) {
        const auto self = weak.lock();
        if (!self || !self->events_.doubleTap) return;
        const auto position = args.GetPosition(self->view_);
        self->events_.doubleTap(self->toImage({position.X, position.Y}));
    });
}

void EditorCanvas::setImageSize(SizeI size) {
    size_ = size;
    zoom_ = 0;
    offsetX_ = offsetY_ = 0;
    dragging_ = panning_ = false;
    image_.Width(size.w);
    image_.Height(size.h);
    layout();
}

void EditorCanvas::setBitmap(const Image& image) { image_.Source(ui::toBitmap(image)); }

void EditorCanvas::clearImage() {
    image_.Source(nullptr);
    shapes_.Children().Clear();
    screen_.Children().Clear();
    floating_.Children().Clear();
    size_ = {};
    dragging_ = panning_ = false;
}

double EditorCanvas::raster() const {
    const auto root = view_.XamlRoot();
    return root ? root.RasterizationScale() : 1.0;
}

double EditorCanvas::fitScale() const {
    const double w = view_.ActualWidth() - 2 * kMargin, h = view_.ActualHeight() - 2 * kMargin;
    if (w <= 0 || h <= 0 || size_.empty()) return 1.0 / raster();
    // Маленький снимок не растягивается: «вписать» не больше 100 %.
    return std::min({w / size_.w, h / size_.h, 1.0 / raster()});
}

void EditorCanvas::layout() {
    if (size_.empty()) return;
    scale_ = zoom_ > 0 ? zoom_ / raster() : fitScale();
    offsetX_ = clampOffset(offsetX_, view_.ActualWidth(), size_.w * scale_);
    offsetY_ = clampOffset(offsetY_, view_.ActualHeight(), size_.h * scale_);
    transform_.ScaleX(scale_);
    transform_.ScaleY(scale_);
    transform_.TranslateX(offsetX_);
    transform_.TranslateY(offsetY_);
    if (events_.viewChanged) events_.viewChanged();
}

void EditorCanvas::zoomTo(double zoom, PointF anchor) {
    const PointF keep = toImage(anchor);
    zoom_ = zoom;
    scale_ = zoom_ > 0 ? zoom_ / raster() : fitScale();
    offsetX_ = anchor.x - keep.x * scale_;
    offsetY_ = anchor.y - keep.y * scale_;
    layout();
}

void EditorCanvas::step(bool closer, PointF anchor) {
    const double fitted = fitScale() * raster();
    const double current = zoom_ > 0 ? zoom_ : fitted;
    double next = closer ? current : 0;
    for (const double value : kSteps) {
        if (closer && value > current * 1.01) {
            next = value;
            break;
        }
        if (!closer && value < current * 0.99 && value > fitted * 1.01) next = value;
    }
    if (next != zoom_) zoomTo(next, anchor);
}

void EditorCanvas::zoomIn() {
    step(true, {static_cast<float>(view_.ActualWidth() / 2), static_cast<float>(view_.ActualHeight() / 2)});
}

void EditorCanvas::zoomOut() {
    step(false, {static_cast<float>(view_.ActualWidth() / 2), static_cast<float>(view_.ActualHeight() / 2)});
}

void EditorCanvas::fit() {
    zoom_ = 0;
    layout();
}

std::wstring EditorCanvas::zoomText() const {
    if (zoom_ <= 0) return L"Вписать";
    return std::to_wstring(std::lround(zoom_ * 100)) + L" %";
}

PointF EditorCanvas::toImage(PointF view) const {
    return {static_cast<float>((view.x - offsetX_) / scale_), static_cast<float>((view.y - offsetY_) / scale_)};
}

PointF EditorCanvas::toScreen(PointF p) const {
    return {static_cast<float>(p.x * scale_ + offsetX_), static_cast<float>(p.y * scale_ + offsetY_)};
}

RectF EditorCanvas::toScreen(const RectF& r) const {
    const PointF at = toScreen(PointF{r.x, r.y});
    return {at.x, at.y, static_cast<float>(r.w * scale_), static_cast<float>(r.h * scale_)};
}

int EditorCanvas::reach() const { return std::max(1, static_cast<int>(std::lround(10.0 / scale_))); }

RectI EditorCanvas::visibleArea() const {
    const PointF a = toImage({0, 0});
    const PointF b = toImage({static_cast<float>(view_.ActualWidth()), static_cast<float>(view_.ActualHeight())});
    const RectI seen = RectI::fromEdges(static_cast<int>(a.x), static_cast<int>(a.y), static_cast<int>(b.x),
                                        static_cast<int>(b.y));
    const RectI area = intersect(seen, {0, 0, size_.w, size_.h});
    return area.empty() ? RectI{0, 0, size_.w, size_.h} : area;
}

void EditorCanvas::setCrosshair(bool on) {
    using namespace winrt::Microsoft::UI::Input;
    if (const auto element = view_.try_as<mux::IUIElementProtected>())
        element.ProtectedCursor(
            InputSystemCursor::Create(on ? InputSystemCursorShape::Cross : InputSystemCursorShape::Arrow));
}

void EditorCanvas::focus() { root_.Focus(mux::FocusState::Programmatic); }

void EditorCanvas::refreshTheme() {
    view_.Background(ui::brush(view_, L"SkWindowBaseBrush"));
    root_.FocusVisualPrimaryBrush(ui::brush(view_, L"SkAccentBrush"));
    root_.FocusVisualPrimaryThickness({2, 2, 2, 2});
}

}  // namespace sk
