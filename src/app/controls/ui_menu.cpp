#include "pch.h"
// Меню, которые открываются снова и снова. WinUI 2.7.2 не возвращает Windows по два объекта (Composition и Event)
// с каждого нового окна-всплывашки, даже закрытого, а программа живёт в трее неделями. Поэтому у окна одно меню
// каждого вида: перед показом меняются только пункты.
#include "../model/app_controller.h"
#include "ui_kit.h"

namespace sk::ui {
namespace {

using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using winrt::hstring;

template <class T>
T reused(FrameworkElement const& anchor, std::wstring_view kind) {
    const auto xaml = anchor.XamlRoot();
    const auto root = xaml ? xaml.Content().try_as<FrameworkElement>() : nullptr;
    const auto key = winrt::box_value(hstring{std::wstring(L"SkPopup").append(kind)});
    const auto busy = winrt::box_value(hstring{std::wstring(L"SkPopupBusy").append(kind)});
    T flyout{nullptr};
    if (root) flyout = root.Resources().TryLookup(key).try_as<T>();
    // Открытое и ещё закрывающееся не трогаем: содержимое сменилось бы на глазах, а повторный показ WinUI пропустила бы.
    if (!flyout || flyout.IsOpen() || root.Resources().HasKey(busy)) {
        flyout = T();
        flyout.ShouldConstrainToRootBounds(false);
        if (root) {
            const auto weak = winrt::make_weak(root);
            flyout.Closing([weak, busy](auto&&, auto&&) {
                if (const auto owner = weak.get()) owner.Resources().Insert(busy, winrt::box_value(true));
            });
            flyout.Closed([weak, busy](auto&&, auto&&) {
                if (const auto owner = weak.get()) owner.Resources().TryRemove(busy);
            });
            root.Resources().Insert(key, flyout);
            root.Resources().TryRemove(busy);
        }
    }
    flyout.AreOpenCloseAnimationsEnabled(!app().state().reducedMotion);
    return flyout;
}

}  // namespace

MenuFlyout makeMenu(FrameworkElement const& anchor, std::wstring_view kind, std::vector<MenuFlyoutSubItem>* nested) {
    const auto menu = reused<MenuFlyout>(anchor, kind);
    if (nested) {
        for (const auto& item : menu.Items())
            if (const auto sub = item.try_as<MenuFlyoutSubItem>()) nested->push_back(sub);
    }
    menu.Items().Clear();
    return menu;
}

MenuFlyoutSubItem nestedMenu(const std::vector<MenuFlyoutSubItem>& nested, Icon icon, std::wstring_view title,
                             std::wstring_view automationId) {
    using Automation::AutomationProperties;
    for (const auto& sub : nested) {
        if (std::wstring_view{AutomationProperties::GetAutomationId(sub)} != automationId) continue;
        sub.Items().Clear();
        return sub;
    }
    MenuFlyoutSubItem sub;
    sub.Text(hstring{title});
    sub.Icon(makeIcon(icon, 16));
    AutomationProperties::SetAutomationId(sub, hstring{automationId});
    return sub;
}

Flyout makeFlyout(FrameworkElement const& anchor, std::wstring_view kind, UIElement const& content) {
    const auto flyout = reused<Flyout>(anchor, kind);
    flyout.Content(content);
    return flyout;
}

}  // namespace sk::ui
