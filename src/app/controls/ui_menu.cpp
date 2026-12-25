#include "pch.h"
// Меню палитры, редактора, истории и настроек. У панели меню своё, в отдельном окне (menu_window.cpp).
// WinUI 2.7.2 не возвращает Windows по два объекта (Composition и Event) с каждого нового окна-всплывашки, даже
// закрытого, а программа живёт в трее неделями. Поэтому у окна одно меню каждого вида: перед показом меняются
// только пункты.
//
// Щелчок мимо открытого меню не пропадает: он доходит до окна под ним. Поэтому кнопка самого меню получает его тоже
// и без проверки closedNow() открыла бы только что закрытое меню снова.
#include "../model/app_controller.h"
#include "ui_kit.h"

namespace sk::ui {
namespace {

using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using winrt::hstring;

constexpr ULONGLONG kSamePress = 100;   // закрытие и нажатие — одно и то же событие ввода
constexpr ULONGLONG kLongClick = 1500;  // дольше кнопку мыши до щелчка не держат

// После выбора пункта и Esc нажатия нет, и быстрый щелчок по той же кнопке должен открыть меню снова.
struct LastClosed {
    winrt::weak_ref<FrameworkElement> anchor;
    ULONGLONG at = 0;
    ULONGLONG pressed = 0;
};
LastClosed& lastClosed() {
    static LastClosed& state = *new LastClosed;  // не разрушается: WinUI закрывается раньше статических объектов
    return state;
}

MenuFlyout reused(FrameworkElement const& anchor, std::wstring_view kind) {
    const auto xaml = anchor.XamlRoot();
    const auto root = xaml ? xaml.Content().try_as<FrameworkElement>() : nullptr;
    const auto key = winrt::box_value(hstring{std::wstring(L"SkPopup").append(kind)});
    const auto busy = winrt::box_value(hstring{std::wstring(L"SkPopupBusy").append(kind)});
    MenuFlyout flyout{nullptr};
    if (root) flyout = root.Resources().TryLookup(key).try_as<MenuFlyout>();
    // Открытое и ещё закрывающееся не трогаем: содержимое сменилось бы на глазах, а повторный показ WinUI пропустила бы.
    if (!flyout || flyout.IsOpen() || root.Resources().HasKey(busy)) {
        flyout = MenuFlyout();
        flyout.ShouldConstrainToRootBounds(false);
        if (root) {
            const auto weak = winrt::make_weak(root);
            flyout.OverlayInputPassThroughElement(root);
            flyout.Closing([weak, busy](auto&& sender, auto&&) {
                const auto anchor = sender.Target();
                lastClosed().anchor = anchor ? winrt::make_weak(anchor) : winrt::weak_ref<FrameworkElement>{};
                lastClosed().at = GetTickCount64();
                if (const auto owner = weak.get()) owner.Resources().Insert(busy, winrt::box_value(true));
            });
            flyout.Closed([weak, busy](auto&&, auto&&) {
                if (const auto owner = weak.get()) owner.Resources().TryRemove(busy);
            });
            if (const auto seen = winrt::box_value(L"SkPopupPress"); !root.Resources().HasKey(seen)) {
                root.Resources().Insert(seen, winrt::box_value(true));
                const Input::PointerEventHandler press{[](auto&&, auto&&) { lastClosed().pressed = GetTickCount64(); }};
                root.AddHandler(UIElement::PointerPressedEvent(), winrt::box_value(press), true);
            }
            root.Resources().Insert(key, flyout);
            root.Resources().TryRemove(busy);
        }
    }
    flyout.AreOpenCloseAnimationsEnabled(!app().state().reducedMotion);
    return flyout;
}

}  // namespace

bool closedNow(FrameworkElement const& anchor) {
    const LastClosed last = std::exchange(lastClosed(), {});
    const ULONGLONG apart = last.at > last.pressed ? last.at - last.pressed : last.pressed - last.at;
    return last.anchor.get() == anchor && apart < kSamePress && GetTickCount64() - last.pressed < kLongClick;
}

MenuFlyout makeMenu(FrameworkElement const& anchor, std::wstring_view kind) {
    const auto menu = reused(anchor, kind);
    menu.Items().Clear();
    return menu;
}

}  // namespace sk::ui
