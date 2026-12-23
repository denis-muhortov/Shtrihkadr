#pragma once
#include <winrt/Microsoft.UI.Xaml.h>

#include "../model/app_controller.h"

namespace sk::panel {

// Меню панели. owner — окно панели: щелчок его не активирует, а меню без активации не закрылось бы
// щелчком мимо и не получало бы клавиши.
void showCameraMenu(winrt::Microsoft::UI::Xaml::FrameworkElement const& anchor, HWND owner);
void showMoreMenu(winrt::Microsoft::UI::Xaml::FrameworkElement const& anchor, HWND owner, int overflow);
// Контекстное меню микрофона и динамика: устройство, громкость в записи, проверка уровня.
void showAudioMenu(winrt::Microsoft::UI::Xaml::FrameworkElement const& anchor, HWND owner, AudioFlow flow);

}  // namespace sk::panel
