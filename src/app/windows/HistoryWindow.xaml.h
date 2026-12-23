#pragma once
#include "HistoryWindow.g.h"

#include <functional>
#include <vector>

#include "../../core/files/history.h"
#include "../controls/SkIcon.h"

namespace winrt::Shtrihkadr::implementation {

// Неподвижная часть окна: кнопки папок, фильтры, пустое состояние. Список ведёт history_view.cpp.
struct HistoryWindow : HistoryWindowT<HistoryWindow> {
    HistoryWindow() = default;

    void init(std::function<void(sk::HistoryFilter)> choose);
    void showFilter(sk::HistoryFilter filter);
    void showEmpty(sk::HistoryFilter filter, bool empty, bool historyEnabled);
    void focusFilter(sk::HistoryFilter filter);
    void paintBrand();

private:
    struct Filter {
        Microsoft::UI::Xaml::Controls::Primitives::ToggleButton button{nullptr};
        Microsoft::UI::Xaml::UIElement mark{nullptr};
    };
    std::vector<Filter> filters_;
};

}  // namespace winrt::Shtrihkadr::implementation

namespace winrt::Shtrihkadr::factory_implementation {
struct HistoryWindow : HistoryWindowT<HistoryWindow, implementation::HistoryWindow> {};
}  // namespace winrt::Shtrihkadr::factory_implementation
