#pragma once
#include <memory>

#include "menu_window.h"

namespace sk {

// Меню панели: снимки, «Ещё», микрофон и динамик. Повторный щелчок по кнопке закрывает её меню.
class PanelMenus {
public:
    using Anchor = winrt::Microsoft::UI::Xaml::FrameworkElement;

    void showCamera(Anchor const& anchor, HWND owner);
    // overflow — что не поместилось на панели, см. PanelWindow::arrange.
    void showMore(Anchor const& anchor, HWND owner, int overflow);
    // Устройство, громкость в записи, проверка уровня.
    void showAudio(Anchor const& anchor, HWND owner, AudioFlow flow);
    void close();

private:
    MenuWindow& window();

    std::unique_ptr<MenuWindow> window_;
    unsigned devicesAsked_ = 0;  // список устройств приходит из фона: показывается только последний
    Lifetime life_;
};

}  // namespace sk
