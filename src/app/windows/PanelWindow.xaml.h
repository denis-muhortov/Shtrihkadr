#pragma once
#include "PanelWindow.g.h"

#include <functional>
#include <string>

#include "../controls/SkIcon.h"
#include "../model/app_controller.h"
#include "../windows/panel_menus.h"

namespace winrt::Shtrihkadr::implementation {

// Ряды панели. Положение окна и подписка на состояние — в panel_view.cpp.
struct PanelWindow : PanelWindowT<PanelWindow> {
    PanelWindow() = default;

    // Команды и меню, один раз. menus живёт столько же, сколько окно.
    void wire(HWND owner, sk::PanelMenus& menus);
    bool apply(sk::AppChange change);   // true — ширина ряда могла измениться
    // 0 — всё на месте; 1 — без пера, щита и подписи «Стоп»; 2 — ещё без камеры и звука при «Внимании»,
    // а длинные надписи ужимаются. textScale — размер текста из параметров Windows, 1–2,25.
    void arrange(int overflow, double textScale);
    void arrangeTab(sk::DockEdge edge);  // язычок у этого края экрана вместо ряда кнопок
    void focusMain();
    void focusFold();  // кнопка, которой сворачивают и разворачивают панель

private:
    void applyState();
    void applyLive();
    void applyTab();
    void applyPopup();
    void watchPress(Microsoft::UI::Xaml::Controls::Button const& button);
    bool closeOpened(sk::PanelPopup popup);
    void wirePopup(Microsoft::UI::Xaml::Controls::Button const& button, sk::PanelPopup popup, std::function<void()> open);
    void applyAudio(sk::AudioFlow flow);
    void applyAttention();
    void applyMeter(sk::AudioFlow flow);
    void limitTexts(int overflow, double textScale);

    sk::PanelMenus* menus_ = nullptr;
    sk::PanelPopup popup_ = sk::PanelPopup::None;    // что раскрыто сейчас: по нему стоят стрелки
    sk::PanelPopup pressed_ = sk::PanelPopup::None;  // что было раскрыто, когда кнопку нажали
    int overflow_ = 0;
    std::wstring liveSize_;  // длины таймера и отсчёта: от них зависит ширина
};

}  // namespace winrt::Shtrihkadr::implementation

namespace winrt::Shtrihkadr::factory_implementation {
struct PanelWindow : PanelWindowT<PanelWindow, implementation::PanelWindow> {};
}  // namespace winrt::Shtrihkadr::factory_implementation
