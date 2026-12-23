#pragma once
#include "FrameCheckWindow.g.h"

#include <functional>
#include <string>

#include "../../core/video/image.h"
#include "../controls/SkIcon.h"

namespace winrt::Shtrihkadr::implementation {

// Кадр или причина, почему его нет, строка состояния и кнопки. Окно, таймер и уменьшение кадра — в frame_check.cpp.
struct FrameCheckWindow : FrameCheckWindowT<FrameCheckWindow> {
    FrameCheckWindow() = default;

    void init(std::function<void()> close);
    void refreshActions();                     // кнопки и строка состояния по app().state()
    void showFrame(const sk::Image& picture);  // уже уменьшенный под область кадра
    void showProblem(const std::wstring& text);
    void clearFrame();                         // растр освобождается
    sk::SizeI stageSize();                     // область кадра в физических пикселях; пусто до разметки
    void focusDefault();                       // «Продолжить», а если нельзя — «Закрыть»
    void announceShown();

private:
    std::wstring stateText() const;

    Microsoft::UI::Xaml::Controls::Panel row_{nullptr};
    Microsoft::UI::Xaml::Controls::Button resume_{nullptr}, refresh_{nullptr}, stop_{nullptr}, close_{nullptr};
    std::wstring problem_;
};

}  // namespace winrt::Shtrihkadr::implementation

namespace winrt::Shtrihkadr::factory_implementation {
struct FrameCheckWindow : FrameCheckWindowT<FrameCheckWindow, implementation::FrameCheckWindow> {};
}  // namespace winrt::Shtrihkadr::factory_implementation
