#pragma once
#include <winrt/Microsoft.UI.Dispatching.h>

#include <memory>

#include "settings_rows.h"

namespace sk::prefs {

// Тестовый участок: подсветка, кольца щелчков и подсказки сочетаний видны так же, как в ролике.
class PointerPreview : public std::enable_shared_from_this<PointerPreview> {
public:
    void build(Form& form);
    void sync();

private:
    void move(const winrt::Windows::Foundation::Point& at);
    void ripple(const winrt::Windows::Foundation::Point& at, bool right);
    void key(std::uint32_t code);

    winrt::Microsoft::UI::Xaml::Controls::Grid area_{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Canvas layer_{nullptr};
    winrt::Microsoft::UI::Xaml::Shapes::Ellipse halo_{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Border hint_{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock hintText_{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock cursorNote_{nullptr};
    winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer hintTimer_{nullptr};
};

}  // namespace sk::prefs
