#pragma once
#include "HelpWindow.g.h"

#include "../controls/SkIcon.h"

namespace winrt::Shtrihkadr::implementation {

// Текст справки задан разметкой, из кода — сочетания, версия и логотипы.
struct HelpWindow : HelpWindowT<HelpWindow> {
    HelpWindow() = default;

    void init();
    void showKeys();    // таблица текущих сочетаний
    void paintBrand();
};

}  // namespace winrt::Shtrihkadr::implementation

namespace winrt::Shtrihkadr::factory_implementation {
struct HelpWindow : HelpWindowT<HelpWindow, implementation::HelpWindow> {};
}  // namespace winrt::Shtrihkadr::factory_implementation
