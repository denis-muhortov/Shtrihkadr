#include "pch.h"
#include "App.xaml.h"

#include "shell/capture_guard.h"

int __stdcall wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    sk::CaptureGuard::install();
    winrt::Microsoft::UI::Xaml::Application::Start(
        [](auto&&) { winrt::make<winrt::Shtrihkadr::implementation::App>(); });
    return 0;
}
