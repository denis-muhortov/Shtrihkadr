#include "pch.h"
#include "App.xaml.h"

#include "windows/PanelWindow.xaml.h"

namespace winrt::Shtrihkadr::implementation {

App::App() {
    UnhandledException([](auto&&, Microsoft::UI::Xaml::UnhandledExceptionEventArgs const& e) {
        if (IsDebuggerPresent()) {
            ::OutputDebugStringW(e.Message().c_str());
            __debugbreak();
        }
    });
}

void App::OnLaunched(Microsoft::UI::Xaml::LaunchActivatedEventArgs const&) {
    auto panel = make<PanelWindow>();
    panel_ = panel;
    get_self<PanelWindow>(panel.as<Shtrihkadr::PanelWindow>())->showInitial();
}

}  // namespace winrt::Shtrihkadr::implementation
