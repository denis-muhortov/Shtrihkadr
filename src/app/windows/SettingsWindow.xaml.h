#pragma once
#include "SettingsWindow.g.h"

#include <functional>
#include <vector>

#include "../controls/SkIcon.h"
#include "../model/app_controller.h"

namespace winrt::Shtrihkadr::implementation {

// Навигация и раскладка окна настроек. Содержимое разделов и фасад — в settings_view.cpp.
struct SettingsWindow : SettingsWindowT<SettingsWindow> {
    SettingsWindow() = default;

    // choose — щелчок по разделу; contentShown — раздел виден или закрыт списком (узкое окно).
    void init(std::function<void(sk::SettingsSection)> choose, std::function<void(bool)> contentShown);
    void select(sk::SettingsSection section);
    void focusNav(sk::SettingsSection section);
    void paintBrand();

private:
    struct Item {
        Microsoft::UI::Xaml::Controls::Primitives::ToggleButton button{nullptr};
        Microsoft::UI::Xaml::Controls::TextBlock title{nullptr};
        Microsoft::UI::Xaml::UIElement chevron{nullptr};
    };

    void buildNavigation();
    void mark();
    void arrange();
    void moveMark(bool animate);
    void appear();

    std::vector<Item> items_;
    std::function<void(sk::SettingsSection)> choose_;
    std::function<void(bool)> contentShown_;
    sk::SettingsSection current_ = sk::SettingsSection::General;
    bool narrow_ = false;
    bool listOpen_ = false;  // только в узком окне: список разделов вместо содержимого
    bool content_ = true;
    bool shown_ = false;  // раздел уже показывался
    double markY_ = -1;   // место указателя; меньше нуля — ещё не поставлен
    Microsoft::UI::Xaml::Media::TranslateTransform markShift_{nullptr};
    Microsoft::UI::Xaml::Media::TranslateTransform hostShift_{nullptr};
    Microsoft::UI::Xaml::Media::Animation::Storyboard markSlide_{nullptr};
};

}  // namespace winrt::Shtrihkadr::implementation

namespace winrt::Shtrihkadr::factory_implementation {
struct SettingsWindow : SettingsWindowT<SettingsWindow, implementation::SettingsWindow> {};
}  // namespace winrt::Shtrihkadr::factory_implementation
