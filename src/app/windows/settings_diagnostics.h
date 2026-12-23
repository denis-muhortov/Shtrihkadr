#pragma once
#include <memory>
#include <string>

#include "settings_rows.h"

namespace sk::prefs {

// Отчёт диагностики: сначала предварительный просмотр, затем копирование или сохранение того же текста.
class DiagnosticsPanel : public std::enable_shared_from_this<DiagnosticsPanel> {
public:
    void build(Form& form, HWND window);
    void close();  // убрать просмотр: при следующем открытии журнал читается заново

private:
    void open();
    void show(std::wstring report);
    void copy();
    void save();
    void say(std::wstring_view message);

    winrt::Microsoft::UI::Xaml::Controls::Button open_{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::StackPanel preview_{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBox text_{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock status_{nullptr};
    std::wstring report_;
    HWND window_ = nullptr;
    int generation_ = 0;
};

}  // namespace sk::prefs
