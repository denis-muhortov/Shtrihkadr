#include "pch.h"
#include "settings_preview.h"

#include <algorithm>

#include "../model/app_controller.h"

namespace sk::prefs {
namespace {

using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using winrt::Windows::Foundation::Point;

Media::SolidColorBrush haloBrush(double opacity) {
    const std::uint32_t argb = app().settings().pointer.haloColor;
    const auto part = [argb](int shift) { return static_cast<std::uint8_t>((argb >> shift) & 0xFF); };
    Media::SolidColorBrush brush(winrt::Windows::UI::Color{255, part(16), part(8), part(0)});
    brush.Opacity(opacity);
    return brush;
}

void put(FrameworkElement const& element, const Point& centre) {
    Canvas::SetLeft(element, centre.X - element.Width() / 2);
    Canvas::SetTop(element, centre.Y - element.Height() / 2);
}

}  // namespace

void PointerPreview::build(Form& form) {
    form.heading(L"Тестовый участок");
    form.note(L"Наведите указатель и щёлкните левой или правой кнопкой. Сочетания проверяются после щелчка.");

    area_ = Grid();
    area_.Height(180);
    area_.CornerRadius({12, 12, 12, 12});
    area_.BorderThickness({1, 1, 1, 1});
    area_.IsTabStop(true);
    area_.UseSystemFocusVisuals(true);
    setId(area_, L"SettingsPointerPreview");
    Automation::AutomationProperties::SetName(area_, L"Тестовый участок эффектов указателя");
    // Вырезает эффекты по краю участка: Canvas сам не обрезает.
    Media::RectangleGeometry clip;
    area_.SizeChanged([clip](auto&&, SizeChangedEventArgs const& e) {
        clip.Rect({0, 0, e.NewSize().Width, e.NewSize().Height});
    });
    area_.Clip(clip);

    layer_ = Canvas();
    halo_ = Shapes::Ellipse();
    halo_.IsHitTestVisible(false);
    setVisible(halo_, false);
    layer_.Children().Append(halo_);
    area_.Children().Append(layer_);

    hintText_ = ui::text(L"", L"SkTextStrong");
    hint_ = Border();
    hint_.CornerRadius({8, 8, 8, 8});
    hint_.Padding({12, 6, 12, 6});
    hint_.Margin({12, 12, 12, 12});
    hint_.HorizontalAlignment(HorizontalAlignment::Right);
    hint_.VerticalAlignment(VerticalAlignment::Bottom);
    hint_.IsHitTestVisible(false);
    hint_.Child(hintText_);
    setVisible(hint_, false);
    area_.Children().Append(hint_);
    form.add(area_);

    cursorNote_ = form.note(L"");

    const auto weak = weak_from_this();
    area_.PointerMoved([weak](auto&&, Input::PointerRoutedEventArgs const& e) {
        if (const auto self = weak.lock()) self->move(e.GetCurrentPoint(self->area_).Position());
    });
    area_.PointerExited([weak](auto&&, auto&&) {
        if (const auto self = weak.lock()) setVisible(self->halo_, false);
    });
    area_.PointerPressed([weak](auto&&, Input::PointerRoutedEventArgs const& e) {
        const auto self = weak.lock();
        if (!self) return;
        self->area_.Focus(FocusState::Pointer);
        const auto point = e.GetCurrentPoint(self->area_);
        self->ripple(point.Position(), point.Properties().IsRightButtonPressed());
        e.Handled(true);
    });
    area_.KeyDown([weak](auto&&, Input::KeyRoutedEventArgs const& e) {
        if (const auto self = weak.lock()) self->key(static_cast<std::uint32_t>(e.Key()));
    });
}

void PointerPreview::sync() {
    const PointerSettings& pointer = app().settings().pointer;
    area_.Background(ui::brush(area_, L"SkControlBrush"));
    area_.BorderBrush(ui::brush(area_, L"SkDividerBrush"));
    hint_.Background(ui::brush(area_, L"SkSurfaceBrush"));
    halo_.Width(pointer.haloSize);
    halo_.Height(pointer.haloSize);
    halo_.Fill(haloBrush(pointer.haloOpacity / 100.0));
    if (!pointer.halo) setVisible(halo_, false);
    cursorNote_.Text(pointer.showCursor ? L"Курсор в ролике виден." : L"Курсор в ролике не виден, эффекты остаются.");
}

void PointerPreview::move(const Point& at) {
    if (!app().settings().pointer.halo) return;
    put(halo_, at);
    setVisible(halo_, true);
}

// Левый щелчок — одно кольцо, правый — двойное; около 350 мс, как в ролике.
void PointerPreview::ripple(const Point& at, bool right) {
    move(at);
    if (!app().settings().pointer.clicks) return;
    const bool reduced = app().state().reducedMotion;
    Media::Animation::Storyboard board;
    std::vector<Shapes::Ellipse> rings;
    for (const double side : right ? std::vector<double>{36.0, 52.0} : std::vector<double>{44.0}) {
        Shapes::Ellipse ring;
        ring.Width(side);
        ring.Height(side);
        ring.StrokeThickness(3);
        ring.Stroke(ui::brush(area_, L"SkTextBrush"));
        ring.IsHitTestVisible(false);
        put(ring, at);
        Media::ScaleTransform scale;
        ring.RenderTransform(scale);
        ring.RenderTransformOrigin({0.5f, 0.5f});
        layer_.Children().Append(ring);
        rings.push_back(ring);
        const auto animate = [&board](DependencyObject const& target, const wchar_t* property, double from,
                                      double to) {
            Media::Animation::DoubleAnimation animation;
            animation.From(from);
            animation.To(to);
            animation.Duration(DurationHelper::FromTimeSpan(std::chrono::milliseconds(350)));
            Media::Animation::Storyboard::SetTarget(animation, target);
            Media::Animation::Storyboard::SetTargetProperty(animation, property);
            board.Children().Append(animation);
        };
        animate(ring, L"Opacity", 1, reduced ? 1 : 0);
        if (!reduced) {
            animate(scale, L"ScaleX", 0.4, 1);
            animate(scale, L"ScaleY", 0.4, 1);
        }
    }
    board.Completed([weak = weak_from_this(), rings](auto&&, auto&&) {
        const auto self = weak.lock();
        if (!self) return;
        for (const auto& ring : rings) {
            std::uint32_t index = 0;
            if (self->layer_.Children().IndexOf(ring, index)) self->layer_.Children().RemoveAt(index);
        }
    });
    board.Begin();
}

void PointerPreview::key(std::uint32_t code) {
    const PointerSettings& pointer = app().settings().pointer;
    if (!pointer.shortcuts) return;
    std::uint32_t modifiers = 0;
    if (GetKeyState(VK_CONTROL) < 0) modifiers |= Hotkey::kCtrl;
    if (GetKeyState(VK_MENU) < 0) modifiers |= Hotkey::kAlt;
    if (GetKeyState(VK_SHIFT) < 0) modifiers |= Hotkey::kShift;
    for (const ShortcutHint& hint : knownShortcutHints()) {
        if (hint.key != code || hint.modifiers != modifiers) continue;
        const auto& allowed = pointer.allowedShortcuts;
        if (std::find(allowed.begin(), allowed.end(), hint.id) == allowed.end()) return;
        hintText_.Text(winrt::hstring{hint.label});
        setVisible(hint_, true);
        if (!hintTimer_) {
            hintTimer_ = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread().CreateTimer();
            hintTimer_.Interval(std::chrono::milliseconds(1200));
            hintTimer_.IsRepeating(false);
            hintTimer_.Tick([weak = weak_from_this()](auto&&, auto&&) {
                if (const auto self = weak.lock()) setVisible(self->hint_, false);
            });
        }
        hintTimer_.Stop();
        hintTimer_.Start();
        return;
    }
}

}  // namespace sk::prefs
