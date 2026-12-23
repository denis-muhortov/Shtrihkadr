#pragma once
#include "SourcePickerWindow.g.h"

#include "../controls/SkIcon.h"
#include "source_types.h"

namespace winrt::Shtrihkadr::implementation {

// Разметка выбора источника. Списки, окно и результат выбора — в source_picker.cpp.
struct SourcePickerWindow : SourcePickerWindowT<SourcePickerWindow> {
    SourcePickerWindow() = default;

    void setup();                                          // подписи и идентификаторы, один раз
    void arrange(sk::picker::Mode mode, sk::picker::Tab tab);  // что видно и какая вкладка выбрана
    void paintTabs();                                      // после смены темы и вкладки
    void showSummary();                                    // выбранный источник внизу
};

}  // namespace winrt::Shtrihkadr::implementation

namespace winrt::Shtrihkadr::factory_implementation {
struct SourcePickerWindow : SourcePickerWindowT<SourcePickerWindow, implementation::SourcePickerWindow> {};
}  // namespace winrt::Shtrihkadr::factory_implementation
