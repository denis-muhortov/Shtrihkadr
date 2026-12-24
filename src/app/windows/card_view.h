#pragma once
#include <functional>

#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "../model/app_types.h"

namespace sk::card {

struct CardElement {
    winrt::Microsoft::UI::Xaml::Controls::Border root{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock title{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Button first{nullptr};  // действие или крестик; пусто у holds без действий
    winrt::Microsoft::UI::Xaml::Controls::Button close{nullptr};  // крестик; пусто у holds
};

struct CardEvents {
    std::function<void(std::size_t)> action;  // номер нажатого действия
    std::function<void()> close;
    std::function<void()> selecting;          // нажали на текст: окну нужен ввод для копирования
};

CardElement buildCard(const CardContent& content, winrt::Microsoft::UI::Xaml::FrameworkElement const& theme,
                      CardEvents events);
// «Ошибка: …» — вид сообщения для диктора, без опоры на значок и цвет.
std::wstring spokenTitle(const CardContent& content);

}  // namespace sk::card
