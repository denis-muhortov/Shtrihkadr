#include "pch.h"
#include "ui_kit.h"

#include <robuffer.h>
#include <winrt/Windows.Storage.Streams.h>

#include <algorithm>
#include <cmath>
#include <cstring>

#include "../model/app_controller.h"

namespace sk::ui {
namespace {

using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using winrt::hstring;

constexpr double kTouchTarget = 44;
bool touched = false;  // увеличен хотя бы один элемент: только тогда есть что возвращать

// Прежнее значение хранится у самого элемента; NaN — своего не было, действует стиль.
void hitSize(FrameworkElement const& element, DependencyProperty const& property, const wchar_t* key, bool touch) {
    const auto name = winrt::box_value(hstring{key});
    if (touch) {
        if (winrt::unbox_value_or<double>(element.GetValue(property), 0) >= kTouchTarget) return;
        const double own = winrt::unbox_value_or<double>(element.ReadLocalValue(property), std::nan(""));
        element.Resources().Insert(name, winrt::box_value(own));
        element.SetValue(property, winrt::box_value(kTouchTarget));
        touched = true;
        return;
    }
    const auto saved = element.Resources().TryLookup(name);
    if (!saved) return;
    const double own = winrt::unbox_value<double>(saved);
    if (std::isnan(own)) element.ClearValue(property);
    else element.SetValue(property, saved);
    element.Resources().Remove(name);
}

// Только то, что положили разметка и код: внутрь шаблонов (полосы прокрутки, части полей) не заходим.
void fitTargets(winrt::Windows::Foundation::IInspectable const& node, bool touch) {
    if (!node) return;
    const auto element = node.try_as<FrameworkElement>();
    if (!element) return;
    const bool button = static_cast<bool>(element.try_as<Primitives::ButtonBase>());
    // Списки, переключатели, ползунки и поля узкими бывают только по высоте.
    if (button || element.try_as<ComboBox>() || element.try_as<ToggleSwitch>() || element.try_as<Slider>() ||
        element.try_as<TextBox>() || element.try_as<NumberBox>()) {
        hitSize(element, FrameworkElement::MinHeightProperty(), L"SkTouchHeight", touch);
        if (button) hitSize(element, FrameworkElement::MinWidthProperty(), L"SkTouchWidth", touch);
    } else if (const auto panel = element.try_as<Panel>()) {
        for (const auto& child : panel.Children()) fitTargets(child, touch);
    } else if (const auto border = element.try_as<Border>()) {
        fitTargets(border.Child(), touch);
    } else if (const auto holder = element.try_as<ContentControl>()) {
        fitTargets(holder.Content(), touch);
    }
}

}  // namespace

std::wstring hotkeyOf(Command command) {
    const auto info = describe(command, app().state());
    if (!info.hotkey) return {};
    const Hotkey& key = app().settings().hotkeys[static_cast<std::size_t>(*info.hotkey)];
    if (!key.enabled || key.empty() || app().hotkeyBusy(*info.hotkey)) return {};
    return hotkeyText(key);
}

void describeElement(Control const& control, std::wstring_view title, std::wstring_view keys) {
    std::wstring tip(title);
    if (!keys.empty()) tip.append(L" · ").append(keys);
    Automation::AutomationProperties::SetName(control, hstring{title});
    if (!keys.empty()) Automation::AutomationProperties::SetAcceleratorKey(control, hstring{keys});
    // Подсказка пересоздаётся только при смене текста: иначе открытая мигает на каждом обновлении.
    const auto current = ToolTipService::GetToolTip(control).try_as<winrt::Windows::Foundation::IPropertyValue>();
    if (!current || current.Type() != winrt::Windows::Foundation::PropertyType::String || current.GetString() != tip)
        ToolTipService::SetToolTip(control, winrt::box_value(hstring{tip}));
}

void refreshCommand(Primitives::ButtonBase const& button, Command command, double iconSize) {
    const auto info = describe(command, app().state());
    describeElement(button, info.title, hotkeyOf(command));
    button.IsEnabled(app().canExecute(command));
    const auto glyph = winrt::to_hstring(iconInfo(info.icon).file);
    if (const auto icon = button.Content().try_as<winrt::Shtrihkadr::SkIcon>()) {
        if (icon.Glyph() != glyph) icon.Glyph(glyph);
    } else if (!button.Content()) {
        button.Content(makeIcon(info.icon, iconSize));
    }
}

void bindCommand(Primitives::ButtonBase const& button, Command command, std::wstring_view automationId) {
    Automation::AutomationProperties::SetAutomationId(button, hstring{automationId});
    button.Click([command](auto&&, auto&&) { app().execute(command); });
    refreshCommand(button, command);
}

MenuFlyout makeMenu() {
    MenuFlyout menu;
    menu.ShouldConstrainToRootBounds(false);
    menu.AreOpenCloseAnimationsEnabled(!app().state().reducedMotion);
    return menu;
}

MenuFlyoutItem menuItem(Icon icon, std::wstring_view title, std::function<void()> run, bool enabled) {
    MenuFlyoutItem item;
    item.Text(hstring{title});
    item.Icon(makeIcon(icon, 16));
    item.IsEnabled(enabled);
    item.Click([run = std::move(run)](auto&&, auto&&) { if (run) run(); });
    return item;
}

MenuFlyoutItem menuItem(Command command) {
    const auto info = describe(command, app().state());
    auto item = menuItem(info.icon, info.title, [command] { app().execute(command); }, app().canExecute(command));
    if (const auto keys = hotkeyOf(command); !keys.empty()) item.KeyboardAcceleratorTextOverride(hstring{keys});
    return item;
}

ToggleMenuFlyoutItem menuToggle(Icon icon, std::wstring_view title, bool on, std::function<void()> run) {
    ToggleMenuFlyoutItem item;
    item.Text(hstring{title});
    item.Icon(makeIcon(icon, 16));
    item.IsChecked(on);
    item.Click([run = std::move(run)](auto&&, auto&&) { if (run) run(); });
    return item;
}

MenuFlyoutSeparator menuSeparator() { return MenuFlyoutSeparator(); }

void applyTouch(FrameworkElement const& root) {
    const bool touch = app().state().touch;
    if (touch || touched) fitTargets(root, touch);
}

TouchLink::TouchLink(FrameworkElement const& root) {
    const auto apply = [weak = winrt::make_weak(root)] {
        if (const auto target = weak.get()) applyTouch(target);
    };
    // Строки списков и карточки появляются после открытия окна.
    root.LayoutUpdated([apply](auto&&, auto&&) { apply(); });
    token_ = app().subscribe([apply](AppChange change) {
        if (has(change, AppChange::Theme)) apply();
    });
}

TouchLink::~TouchLink() { app().unsubscribe(token_); }

Style style(std::wstring_view key) {
    return Application::Current().Resources().Lookup(winrt::box_value(hstring{key})).as<Style>();
}

Media::Brush brush(FrameworkElement const& element, std::wstring_view key) {
    const auto name = winrt::box_value(hstring{key});
    const wchar_t* theme = app().state().highContrast ? L"HighContrast"
                           : element.ActualTheme() == ElementTheme::Dark ? L"Dark" : L"Light";
    for (const auto& merged : Application::Current().Resources().MergedDictionaries()) {
        const auto themes = merged.ThemeDictionaries();
        const auto dictionary = themes.TryLookup(winrt::box_value(hstring{theme})).try_as<ResourceDictionary>();
        if (!dictionary) continue;
        if (const auto found = dictionary.TryLookup(name).try_as<Media::Brush>()) return found;
    }
    return Application::Current().Resources().Lookup(name).as<Media::Brush>();
}

TextBlock text(std::wstring_view value, std::wstring_view styleKey) {
    TextBlock block;
    block.Style(style(styleKey));
    block.Text(hstring{value});
    return block;
}

StackPanel iconLabel(Icon icon, std::wstring_view title, double iconSize) {
    StackPanel row;
    row.Orientation(Orientation::Horizontal);
    row.Spacing(8);
    row.Children().Append(makeIcon(icon, iconSize));
    TextBlock label;  // без стиля: цвет наследуется от кнопки
    label.Text(hstring{title});
    label.VerticalAlignment(VerticalAlignment::Center);
    row.Children().Append(label);
    return row;
}

Button textButton(Icon icon, std::wstring_view title, std::wstring_view styleKey, std::function<void()> run) {
    Button button;
    button.Style(style(styleKey));
    button.Content(iconLabel(icon, title));
    Automation::AutomationProperties::SetName(button, hstring{title});
    button.Click([run = std::move(run)](auto&&, auto&&) { if (run) run(); });
    return button;
}

Media::ImageSource toBitmap(const Image& image, int maxSide) {
    if (image.empty()) return nullptr;
    const int longest = std::max(image.size.w, image.size.h);
    const int step = maxSide > 0 ? std::max(1, longest / maxSide) : 1;
    const int w = std::max(1, image.size.w / step), h = std::max(1, image.size.h / step);
    Media::Imaging::WriteableBitmap bitmap(w, h);
    std::uint8_t* pixels = nullptr;
    winrt::check_hresult(
        bitmap.PixelBuffer().as<::Windows::Storage::Streams::IBufferByteAccess>()->Buffer(&pixels));
    for (int y = 0; y < h; ++y) {
        std::uint8_t* out = pixels + static_cast<std::size_t>(y) * static_cast<std::size_t>(w) * 4;
        if (step == 1) {
            std::memcpy(out, image.row(y), static_cast<std::size_t>(w) * 4);
        } else {
            // Среднее по клетке: у простого прореживания текст на обложке превращается в шум.
            for (int x = 0; x < w; ++x) {
                unsigned sum[3]{};
                for (int dy = 0; dy < step; ++dy) {
                    const std::uint8_t* in = image.row(y * step + dy) + static_cast<std::size_t>(x) * static_cast<std::size_t>(step) * 4;
                    for (int dx = 0; dx < step; ++dx, in += 4)
                        for (int c = 0; c < 3; ++c) sum[c] += in[c];
                }
                const unsigned count = static_cast<unsigned>(step * step);
                for (int c = 0; c < 3; ++c) out[x * 4 + c] = static_cast<std::uint8_t>(sum[c] / count);
            }
        }
        for (int x = 0; x < w; ++x) out[x * 4 + 3] = 255;
    }
    bitmap.Invalidate();
    return bitmap;
}

bool holdsFocus(UIElement const& element) {
    const auto root = element ? element.XamlRoot() : nullptr;
    if (!root) return false;
    auto node = Input::FocusManager::GetFocusedElement(root).try_as<DependencyObject>();
    const auto wanted = element.as<DependencyObject>();
    while (node && node != wanted) node = Media::VisualTreeHelper::GetParent(node);
    return node != nullptr;
}

void announce(UIElement const& element, std::wstring_view message, bool important) {
    using namespace Automation::Peers;
    if (message.empty()) return;
    const auto peer = FrameworkElementAutomationPeer::CreatePeerForElement(element);
    if (!peer) return;
    peer.RaiseNotificationEvent(important ? AutomationNotificationKind::ActionAborted
                                          : AutomationNotificationKind::ActionCompleted,
                                important ? AutomationNotificationProcessing::ImportantMostRecent
                                          : AutomationNotificationProcessing::MostRecent,
                                hstring{message}, L"SkStatus");
}

void slideIn(UIElement const& element) {
    if (app().state().reducedMotion) {
        element.Opacity(1);
        return;
    }
    using namespace Media::Animation;
    Media::TranslateTransform shift;
    element.RenderTransform(shift);
    const auto animate = [](DependencyObject const& target, const wchar_t* property, double from, double to) {
        DoubleAnimation a;
        a.From(from);
        a.To(to);
        a.Duration(DurationHelper::FromTimeSpan(std::chrono::milliseconds(140)));
        CubicEase ease;
        ease.EasingMode(EasingMode::EaseOut);
        a.EasingFunction(ease);
        Storyboard::SetTarget(a, target);
        Storyboard::SetTargetProperty(a, property);
        return a;
    };
    Storyboard board;
    board.Children().Append(animate(element, L"Opacity", 0, 1));
    board.Children().Append(animate(shift, L"Y", 4, 0));
    board.Begin();
}

}  // namespace sk::ui
