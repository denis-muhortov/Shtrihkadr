#pragma once
// Список масок: Tab обходит участки, фокус выбирает, стрелки (на уровне окна) двигают выбранный.
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "editor_controls.h"

namespace sk {

// «Участок 2, Плашка, 200 × 40»: имя строки списка и объявление при переборе клавишами.
std::wstring maskLabel(const std::vector<Mask>& masks, std::uint32_t id);

class MaskList : public std::enable_shared_from_this<MaskList> {
public:
    static std::shared_ptr<MaskList> create(winrt::Microsoft::UI::Xaml::Controls::StackPanel const& host,
                                            std::function<void(std::uint32_t)> pick);
    void show(const std::vector<Mask>& masks, std::uint32_t selected);
    void clear();
    bool hasFocus() const;
    bool focus(std::uint32_t id);  // false — такой строки нет

private:
    struct Row {
        std::uint32_t id = 0;
        winrt::Microsoft::UI::Xaml::Controls::Primitives::ToggleButton button{nullptr};
        winrt::Microsoft::UI::Xaml::Controls::TextBlock title{nullptr}, size{nullptr};
        winrt::Microsoft::UI::Xaml::UIElement mark{nullptr};
        winrt::Shtrihkadr::SkIcon icon{nullptr};
    };
    explicit MaskList(std::function<void(std::uint32_t)> pick) : pick_(std::move(pick)) {}
    Row makeRow(std::uint32_t id);
    bool sameRows(const std::vector<Mask>& masks) const;

    winrt::Microsoft::UI::Xaml::Controls::StackPanel host_{nullptr};
    std::function<void(std::uint32_t)> pick_;
    std::vector<Row> rows_;
};

}  // namespace sk
