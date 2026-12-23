#pragma once
#include "PaletteWindow.g.h"

#include "../controls/SkIcon.h"
#include "../model/app_controller.h"

namespace winrt::Shtrihkadr::implementation {

// Кнопки палитры. Положение окна и подписка на состояние — в palette_view.cpp.
struct PaletteWindow : PaletteWindowT<PaletteWindow> {
    PaletteWindow() = default;

    void wire(HWND owner);   // один раз
    void apply();            // инструмент, стиль и доступность из app().ink()
    void arrange(int fold);  // 0 — всё в ряд, 1 — фигуры в одном меню, 2 — ещё и в два ряда

private:
    enum class Menu { Brushes, Shapes, Colors, Widths, Sizes };
    void wireMenu(Microsoft::UI::Xaml::Controls::Primitives::ButtonBase const& button, Menu menu, bool onClick);
    void showMenu(Menu menu, Microsoft::UI::Xaml::FrameworkElement const& anchor);

    HWND owner_ = nullptr;
    int fold_ = 0;
    sk::InkTool shape_ = sk::InkTool::Arrow;  // значок свёрнутого меню фигур
    Microsoft::UI::Dispatching::DispatcherQueueTimer hold_{nullptr};  // долгое нажатие мышью
    Microsoft::UI::Xaml::FrameworkElement held_{nullptr};
    Menu heldMenu_ = Menu::Brushes;
};

}  // namespace winrt::Shtrihkadr::implementation

namespace winrt::Shtrihkadr::factory_implementation {
struct PaletteWindow : PaletteWindowT<PaletteWindow, implementation::PaletteWindow> {};
}  // namespace winrt::Shtrihkadr::factory_implementation
