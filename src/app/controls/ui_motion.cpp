#include "pch.h"
// Движение интерфейса: появление, поворот стрелок, отклик на нажатие. При уменьшенном движении сдвигов и масштаба нет.
#include <chrono>
#include <memory>
#include <utility>

#include "../model/app_controller.h"
#include "ui_kit.h"

namespace sk::ui {
namespace {

using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using namespace winrt::Microsoft::UI::Xaml::Media::Animation;
using winrt::Windows::Foundation::IInspectable;

constexpr int kAppearMs = 140, kTurnMs = 180, kPressMs = 70, kReleaseMs = 160;

bool still() { return app().state().reducedMotion; }

DoubleAnimation animation(DependencyObject const& target, const wchar_t* property, double to, int ms) {
    DoubleAnimation a;
    a.To(to);
    a.Duration(DurationHelper::FromTimeSpan(std::chrono::milliseconds(ms)));
    CubicEase ease;
    ease.EasingMode(EasingMode::EaseOut);
    a.EasingFunction(ease);
    Storyboard::SetTarget(a, target);
    Storyboard::SetTargetProperty(a, property);
    return a;
}

void scaleTo(UIElement const& element, double scale, int ms) {
    auto transform = element.RenderTransform().try_as<Media::ScaleTransform>();
    if (!transform) {
        transform = Media::ScaleTransform();
        element.RenderTransformOrigin({0.5f, 0.5f});
        element.RenderTransform(transform);
    }
    Storyboard board;
    board.Children().Append(animation(transform, L"ScaleX", scale, ms));
    board.Children().Append(animation(transform, L"ScaleY", scale, ms));
    board.Begin();
}

Primitives::ButtonBase buttonAt(IInspectable const& source) {
    auto node = source.try_as<DependencyObject>();
    while (node) {
        if (const auto button = node.try_as<Primitives::ButtonBase>()) return button;
        node = Media::VisualTreeHelper::GetParent(node);
    }
    return nullptr;
}

// Сжимается только содержимое. Сама кнопка и её подложка на месте: иначе у края она ушла бы из-под указателя
// и щелчок пропал бы.
ContentPresenter faceOf(DependencyObject const& node, int depth) {
    if (depth == 0) return nullptr;
    const int count = Media::VisualTreeHelper::GetChildrenCount(node);
    for (int i = 0; i < count; ++i) {
        const auto child = Media::VisualTreeHelper::GetChild(node, i);
        if (const auto face = child.try_as<ContentPresenter>()) return face;
        if (const auto face = faceOf(child, depth - 1)) return face;
    }
    return nullptr;
}

}  // namespace

void slideIn(UIElement const& element, double fromY) {
    if (still()) {
        element.Opacity(1);
        return;
    }
    Media::TranslateTransform shift;
    element.RenderTransform(shift);
    const auto fade = animation(element, L"Opacity", 1, kAppearMs);
    fade.From(0.0);
    const auto move = animation(shift, L"Y", 0, kAppearMs);
    move.From(fromY);
    Storyboard board;
    board.Children().Append(fade);
    board.Children().Append(move);
    board.Begin();
}

void fadeIn(UIElement const& element) {
    // До загрузки окна проявлять нечего: элемент просто сразу виден.
    const auto loaded = element.try_as<FrameworkElement>();
    if (still() || !loaded || !loaded.IsLoaded()) return;
    const auto fade = animation(element, L"Opacity", 1, kAppearMs);
    fade.From(0.0);
    Storyboard board;
    board.Children().Append(fade);
    board.Begin();
}

void turnTo(UIElement const& element, double angle) {
    auto turn = element.RenderTransform().try_as<Media::RotateTransform>();
    if (!turn) {
        turn = Media::RotateTransform();
        element.RenderTransformOrigin({0.5f, 0.5f});
        element.RenderTransform(turn);
    }
    // Всегда анимацией, хоть и мгновенной: значение, которое держит прежняя, присваиванием не меняется.
    Storyboard board;
    board.Children().Append(animation(turn, L"Angle", angle, still() ? 0 : kTurnMs));
    board.Begin();
}

void pressFeedback(UIElement const& root) {
    const auto pressed = std::make_shared<winrt::weak_ref<UIElement>>();
    const Input::PointerEventHandler press{[pressed](auto&&, Input::PointerRoutedEventArgs const& args) {
        if (still()) return;
        const auto button = buttonAt(args.OriginalSource());
        if (!button || !button.IsEnabled()) return;
        const auto face = faceOf(button, 3);
        if (!face) return;
        const auto transform = face.RenderTransform();
        if (transform && !transform.try_as<Media::ScaleTransform>()) return;  // им уже управляет другая анимация
        *pressed = winrt::make_weak(face.as<UIElement>());
        // Широкая строка от того же множителя «прыгала» бы заметнее значка.
        const double width = face.ActualWidth();
        scaleTo(face, width < 64 ? 0.88 : width < 200 ? 0.96 : 0.985, kPressMs);
    }};
    const Input::PointerEventHandler release{[pressed](auto&&, auto&&) {
        const auto face = std::exchange(*pressed, winrt::weak_ref<UIElement>{}).get();
        if (face) scaleTo(face, 1, kReleaseMs);
    }};
    // Кнопка помечает нажатия обработанными, поэтому подписка через AddHandler.
    root.AddHandler(UIElement::PointerPressedEvent(), winrt::box_value(press), true);
    root.AddHandler(UIElement::PointerReleasedEvent(), winrt::box_value(release), true);
    root.AddHandler(UIElement::PointerCaptureLostEvent(), winrt::box_value(release), true);
    root.AddHandler(UIElement::PointerCanceledEvent(), winrt::box_value(release), true);
}

}  // namespace sk::ui
