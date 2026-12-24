#include "pch.h"
// Подсказки при наведении и фокусе клавиатуры. Своя замена ToolTipService: тот создаёт окно на каждый показ, а
// WinUI 2.7.2 не возвращает Windows по два объекта с каждого (см. ui_menu.cpp). Здесь на окно одна подсказка.
#include <chrono>

#include "ui_kit.h"

namespace sk::ui {
namespace {

using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using winrt::hstring;
using winrt::Windows::Foundation::IInspectable;
using Clock = std::chrono::steady_clock;

constexpr auto kDelay = std::chrono::milliseconds(600);
constexpr auto kNextDelay = std::chrono::milliseconds(100);   // соседняя кнопка сразу после первой подсказки
constexpr auto kChain = std::chrono::milliseconds(400);
constexpr auto kWatch = std::chrono::milliseconds(200);       // хозяина могли скрыть без ухода указателя
constexpr wchar_t kName[] = L"SkTip";

struct Tips {
    winrt::weak_ref<FrameworkElement> owner;  // ждёт подсказку или уже показывает её
    winrt::weak_ref<Primitives::Popup> open;
    DispatcherTimer timer;
    Clock::time_point closed{};
};

void tick();

// Только поток интерфейса. Не разрушается: при выходе из процесса WinUI закрывается раньше статических объектов.
Tips& tips() {
    static Tips& state = *[] {
        auto* created = new Tips;
        created->timer.Tick([](auto&&, auto&&) { tick(); });
        return created;
    }();
    return state;
}

hstring tipOf(FrameworkElement const& element) {
    const auto stored = element.Resources().TryLookup(winrt::box_value(hstring{kName}));
    return winrt::unbox_value_or<hstring>(stored, hstring{});
}

bool shown(FrameworkElement const& element) {
    const auto root = element.XamlRoot();
    if (!element.IsLoaded() || !root || !root.IsHostVisible()) return false;
    for (DependencyObject node = element; node; node = Media::VisualTreeHelper::GetParent(node)) {
        const auto part = node.try_as<UIElement>();
        if (part && part.Visibility() == Visibility::Collapsed) return false;
    }
    return true;
}

// Лежит в корне окна: оттуда берёт тему и вместе с окном исчезает.
Primitives::Popup popupFor(FrameworkElement const& owner) {
    const auto root = owner.XamlRoot().Content().try_as<Panel>();
    if (!root) return nullptr;
    for (const auto& child : root.Children()) {
        const auto found = child.try_as<Primitives::Popup>();
        if (found && std::wstring_view{found.Name()} == kName) return found;
    }
    const auto label = text({}, L"SkTipText");
    Automation::AutomationProperties::SetAutomationId(label, L"Tip");
    Border card;
    card.Style(style(L"SkTipCard"));
    card.Child(label);
    Primitives::Popup popup;
    popup.Name(kName);
    popup.IsHitTestVisible(false);
    popup.ShouldConstrainToRootBounds(false);
    popup.DesiredPlacement(Primitives::PopupPlacementMode::Top);  // у края экрана WinUI сама выберет другую сторону
    popup.Child(card);
    root.Children().Append(popup);
    return popup;
}

void setText(Primitives::Popup const& popup, hstring const& value) {
    popup.Child().as<Border>().Child().as<TextBlock>().Text(value);
}

void hide() {
    Tips& state = tips();
    state.timer.Stop();
    state.owner = nullptr;
    const auto popup = std::exchange(state.open, nullptr).get();
    if (!popup || !popup.IsOpen()) return;
    popup.IsOpen(false);
    state.closed = Clock::now();
}

void show(FrameworkElement const& owner) {
    const hstring value = tipOf(owner);
    const auto popup = value.empty() ? nullptr : popupFor(owner);
    if (!popup) return hide();
    Tips& state = tips();
    setText(popup, value);
    popup.PlacementTarget(owner);
    popup.IsOpen(true);
    state.owner = winrt::make_weak(owner);
    state.open = winrt::make_weak(popup);
    state.timer.Interval(kWatch);
    state.timer.Start();
}

void tick() {
    const auto owner = tips().owner.get();
    if (!owner || !shown(owner)) return hide();
    if (!tips().open.get()) show(owner);
}

void enter(IInspectable const& sender) {
    hide();
    Tips& state = tips();
    state.owner = winrt::make_weak(sender.as<FrameworkElement>());
    state.timer.Interval(Clock::now() - state.closed < kChain ? kNextDelay : kDelay);
    state.timer.Start();
}

void leave(IInspectable const& sender) {
    if (tips().owner.get() == sender.try_as<FrameworkElement>()) hide();
}

void watch(FrameworkElement const& element) {
    using winrt::Microsoft::UI::Input::HoldingState;
    using winrt::Microsoft::UI::Input::PointerDeviceType;
    const auto gone = [](IInspectable const& sender, auto&&) { leave(sender); };
    element.PointerEntered([](IInspectable const& sender, Input::PointerRoutedEventArgs const& args) {
        // Пальцем подсказку вызывают удержанием: у касания нет наведения.
        if (args.Pointer().PointerDeviceType() != PointerDeviceType::Touch) enter(sender);
    });
    element.Holding([](IInspectable const& sender, Input::HoldingRoutedEventArgs const& args) {
        if (args.HoldingState() == HoldingState::Started) show(sender.as<FrameworkElement>());
        else leave(sender);
    });
    element.PointerExited(gone);
    element.PointerCanceled(gone);
    element.PointerCaptureLost(gone);
    element.LostFocus(gone);
    element.Unloaded(gone);
    // Кнопка помечает нажатия обработанными: обычный обработчик их не увидел бы.
    element.AddHandler(UIElement::PointerPressedEvent(), winrt::box_value(Input::PointerEventHandler(gone)), true);
    element.AddHandler(UIElement::KeyDownEvent(), winrt::box_value(Input::KeyEventHandler(gone)), true);
    // Только фокус, пришедший с клавиатуры: после сочетания клавиш подсказка сама не выскакивает.
    element.GotFocus([](IInspectable const& sender, auto&&) {
        const auto control = sender.try_as<Control>();
        if (control && control.FocusState() == FocusState::Keyboard) enter(sender);
    });
}

}  // namespace

void setTip(FrameworkElement const& element, std::wstring_view value) {
    const auto resources = element.Resources();
    const auto key = winrt::box_value(hstring{kName});
    const auto stored = resources.TryLookup(key);
    if (!stored && value.empty()) return;
    if (stored && std::wstring_view{winrt::unbox_value<hstring>(stored)} == value) return;
    resources.Insert(key, winrt::box_value(hstring{value}));
    if (!stored) return watch(element);
    const auto popup = tips().open.get();
    if (!popup || tips().owner.get() != element) return;
    if (value.empty()) hide();
    else setText(popup, hstring{value});
}

}  // namespace sk::ui
