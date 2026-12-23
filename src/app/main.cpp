#include "pch.h"
#include "App.xaml.h"

#include <shellapi.h>

#include <string_view>

#include "shell/capture_guard.h"
#include "shell/system_events.h"

namespace {

// --login: запуск вместе с Windows, панель появляется без перехвата фокуса.
// --quit: команда установщика, закрыть работающую копию. Во время записи она не выполняется.
bool hasArgument(std::wstring_view name) {
    int count = 0;
    LPWSTR* arguments = CommandLineToArgvW(GetCommandLineW(), &count);
    bool found = false;
    for (int i = 1; arguments && i < count; ++i) found = found || name == arguments[i];
    LocalFree(arguments);
    return found;
}

}  // namespace

int __stdcall wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    const sk::SingleInstance instance;
    if (hasArgument(L"--quit")) {
        if (!instance.first()) sk::SingleInstance::send(sk::RemoteCommand::Quit);
        return 0;
    }
    const bool atLogin = hasArgument(L"--login");
    if (!instance.first()) {
        // Вход в Windows при уже открытой программе ничего не меняет, обычный запуск возвращает панель.
        if (!atLogin) sk::SingleInstance::send(sk::RemoteCommand::Show);
        return 0;
    }
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    sk::CaptureGuard::install();
    winrt::Microsoft::UI::Xaml::Application::Start([atLogin](auto&&) {
        winrt::make<winrt::Shtrihkadr::implementation::App>(atLogin);
    });
    return 0;
}
