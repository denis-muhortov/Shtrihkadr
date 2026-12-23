#include "pch.h"
#include "App.xaml.h"

#include "../engine/platform/journal.h"
#include "shell/window_host.h"

namespace winrt::Shtrihkadr::implementation {

App::App(bool atLogin) : atLogin_(atLogin) {
    UnhandledException([](auto&&, Microsoft::UI::Xaml::UnhandledExceptionEventArgs const& e) {
        // Текст исключения может содержать путь к файлу пользователя, поэтому в журнал идёт только код.
        sk::journalError("app.unhandled", sk::hrError(sk::ErrorCode::NotSupported, e.Exception()));
        if (IsDebuggerPresent()) {
            ::OutputDebugStringW(e.Message().c_str());
            __debugbreak();
        }
    });
}

void App::OnLaunched(Microsoft::UI::Xaml::LaunchActivatedEventArgs const&) {
    // Программа живёт в трее: закрытие последнего окна не должно завершать процесс.
    DispatcherShutdownMode(Microsoft::UI::Xaml::DispatcherShutdownMode::OnExplicitShutdown);
    sk::app().start(sk::createWindowHost(), atLogin_);
}

}  // namespace winrt::Shtrihkadr::implementation
