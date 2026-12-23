#pragma once
#include "CardStackWindow.g.h"

namespace winrt::Shtrihkadr::implementation {

// Только разметка: карточки строит card_view.cpp, окном управляет card_stack.cpp.
struct CardStackWindow : CardStackWindowT<CardStackWindow> {
    CardStackWindow() = default;
};

}  // namespace winrt::Shtrihkadr::implementation

namespace winrt::Shtrihkadr::factory_implementation {
struct CardStackWindow : CardStackWindowT<CardStackWindow, implementation::CardStackWindow> {};
}  // namespace winrt::Shtrihkadr::factory_implementation
