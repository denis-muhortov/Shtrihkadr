#pragma once
#include <memory>
#include <vector>

#include "../model/app_controller.h"
#include "settings_rows.h"

namespace sk::prefs {

// Незавершённые записи: восстановить рядом, собрать в другую папку или удалить.
class RecoveryList : public std::enable_shared_from_this<RecoveryList> {
public:
    void build(Form& form, HWND window, const mux::FrameworkElement& root);
    void reload();

private:
    void show(std::vector<UnfinishedSession> sessions);
    void append(const UnfinishedSession& session, int number);
    void lock(winrt::Microsoft::UI::Xaml::Controls::StackPanel const& buttons);

    winrt::Microsoft::UI::Xaml::Controls::StackPanel list_{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock empty_{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Button refresh_{nullptr};
    mux::FrameworkElement root_{nullptr};
    HWND window_ = nullptr;
    int generation_ = 0;
};

}  // namespace sk::prefs
