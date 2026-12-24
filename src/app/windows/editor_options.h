#pragma once
// Строка свойств под инструментами: цвет, толщина, заливка, размер текста, обрезка и выбранный объект.
#include <functional>
#include <memory>
#include <optional>

#include "editor_controls.h"

namespace sk {

struct OptionsState {
    bool color = false, width = false, fill = false, fontSize = false;
    std::uint32_t argb = 0;
    int widthValue = 4;
    bool filled = false;
    int fontValue = 28;
    bool crop = false, cropPending = false, cropSet = false;
    bool removable = false;
    bool add = false;  // выбран инструмент маски: участок можно добавить без мыши
    std::optional<MaskKind> maskKind;  // выбранная маска
    bool maskWarning = false;
    std::wstring hint;  // что сделать выбранным инструментом
};

struct OptionsActions {
    std::function<void(std::uint32_t)> color;
    std::function<void(int)> width, fontSize;
    std::function<void(bool)> fill;
    std::function<void()> applyCrop, resetCrop, remove, add;
    std::function<void(MaskKind)> maskKind;
    winrt::Microsoft::UI::Xaml::Controls::Control canvas{nullptr};  // сюда уходит фокус с выключаемой кнопки
};

class OptionsBar : public std::enable_shared_from_this<OptionsBar> {
public:
    static std::shared_ptr<OptionsBar> create(winrt::Microsoft::UI::Xaml::Controls::StackPanel const& host,
                                              std::wstring_view idPrefix, OptionsActions actions);
    void show(const OptionsState& state);

private:
    explicit OptionsBar(OptionsActions actions) : actions_(std::move(actions)) {}
    void build(winrt::Microsoft::UI::Xaml::Controls::StackPanel const& host, std::wstring_view idPrefix);
    void openColors();
    void openWidths();
    void openFontSizes();
    void openKinds();

    OptionsActions actions_;
    OptionsState state_;
    winrt::Microsoft::UI::Xaml::Controls::Button color_{nullptr}, width_{nullptr}, font_{nullptr}, kind_{nullptr},
        apply_{nullptr}, reset_{nullptr}, remove_{nullptr}, add_{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Primitives::ToggleButton fill_{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock note_{nullptr};
    std::wstring prefix_;
};

}  // namespace sk
