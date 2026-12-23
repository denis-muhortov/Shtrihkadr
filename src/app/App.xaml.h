#pragma once
#include "App.xaml.g.h"

namespace winrt::Shtrihkadr::implementation {

// Код ошибки идёт в журнал. Текст может содержать путь к файлу пользователя, поэтому он пишется
// в logs\errors.txt только при SK_TRACE_ERRORS=1.
void reportFailure(const char* event, hresult code, std::wstring_view text);

struct App : AppT<App> {
    explicit App(bool atLogin);
    void OnLaunched(Microsoft::UI::Xaml::LaunchActivatedEventArgs const&);

private:
    bool atLogin_ = false;
};

}  // namespace winrt::Shtrihkadr::implementation
