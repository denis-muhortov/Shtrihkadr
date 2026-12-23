#pragma once
#include <winrt/Microsoft.UI.Xaml.Controls.h>

namespace sk::card {

// Ряд кнопок с переносом: в WinUI такой панели нет.
winrt::Microsoft::UI::Xaml::Controls::Panel makeWrapPanel(float gap);

}  // namespace sk::card
