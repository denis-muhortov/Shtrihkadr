#pragma once
#include "App.xaml.g.h"

namespace winrt::Shtrihkadr::implementation {

struct App : AppT<App> {
    explicit App(bool atLogin);
    void OnLaunched(Microsoft::UI::Xaml::LaunchActivatedEventArgs const&);

private:
    bool atLogin_ = false;
};

}  // namespace winrt::Shtrihkadr::implementation
