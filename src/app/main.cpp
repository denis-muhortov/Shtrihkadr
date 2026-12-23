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
    winrt::hresult failure = S_OK;
    try {
        winrt::Microsoft::UI::Xaml::Application::Start([atLogin, &failure](auto&&) {
            try {
                winrt::make<winrt::Shtrihkadr::implementation::App>(atLogin);
            } catch (const winrt::hresult_error& e) {
                winrt::Shtrihkadr::implementation::reportFailure("app.create", e.code(), e.message());
                failure = e.code();
                PostQuitMessage(1);
            }
        });
    } catch (const winrt::hresult_error& e) {
        winrt::Shtrihkadr::implementation::reportFailure("app.xaml", e.code(), e.message());
        failure = e.code();
    }
    if (SUCCEEDED(failure)) return 0;
    if (!atLogin) {
        wchar_t text[200]{};
        swprintf_s(text, L"Штрихкадр не запустился. Установите программу заново: ролики, снимки и настройки сохранятся.\n\nКод: 0x%08X",
                   static_cast<unsigned>(failure.value));
        MessageBoxW(nullptr, text, L"Штрихкадр", MB_OK | MB_ICONERROR);
    }
    return 1;
}
