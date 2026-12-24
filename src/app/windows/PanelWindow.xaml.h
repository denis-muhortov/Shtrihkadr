#pragma once
#include "PanelWindow.g.h"

#include <string>

#include "../controls/SkIcon.h"
#include "../model/app_controller.h"

namespace winrt::Shtrihkadr::implementation {

// Ряды панели. Положение окна и подписка на состояние — в panel_view.cpp.
struct PanelWindow : PanelWindowT<PanelWindow> {
    PanelWindow() = default;

    void wire(HWND owner);              // команды и меню, один раз
    bool apply(sk::AppChange change);   // true — ширина ряда могла измениться
    // 0 — всё на месте; 1 — без пера, щита и подписи «Стоп»; 2 — ещё без камеры и звука при «Внимании»,
    // а длинные надписи ужимаются. textScale — размер текста из параметров Windows, 1–2,25.
    void arrange(int overflow, double textScale);
    void focusMain();
    void focusCompact();  // кнопка, которой сворачивают и разворачивают панель

private:
    void applyState();
    void applyLive();
    void applyAudio(sk::AudioFlow flow);
    void applyAttention();
    void applyMeter(sk::AudioFlow flow);
    void limitTexts(int overflow, double textScale);

    int overflow_ = 0;
    std::wstring liveSize_;  // длины таймера и отсчёта: от них зависит ширина
};

}  // namespace winrt::Shtrihkadr::implementation

namespace winrt::Shtrihkadr::factory_implementation {
struct PanelWindow : PanelWindowT<PanelWindow, implementation::PanelWindow> {};
}  // namespace winrt::Shtrihkadr::factory_implementation
