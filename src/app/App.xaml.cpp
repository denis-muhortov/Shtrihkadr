#include "pch.h"
#include "App.xaml.h"

#include <fstream>

#include "../engine/platform/journal.h"
#include "../engine/platform/shell.h"
#include "shell/window_host.h"

namespace winrt::Shtrihkadr::implementation {

void reportFailure(const char* event, hresult code, std::wstring_view text) {
    sk::journalError(event, sk::hrError(sk::ErrorCode::NotSupported, code));
    wchar_t trace[2]{};
    if (GetEnvironmentVariableW(L"SK_TRACE_ERRORS", trace, 2) != 1 || trace[0] != L'1') return;
    std::error_code ignored;
    const auto folder = sk::appDataFolder() / L"logs";
    std::filesystem::create_directories(folder, ignored);
    std::ofstream(folder / L"errors.txt", std::ios::app | std::ios::binary) << event << ": " << to_string(text) << "\n";
}

App::App(bool atLogin) : atLogin_(atLogin) {
    UnhandledException([](auto&&, Microsoft::UI::Xaml::UnhandledExceptionEventArgs const& e) {
        reportFailure("app.unhandled", e.Exception(), e.Message());
        if (IsDebuggerPresent()) {
            ::OutputDebugStringW(e.Message().c_str());
            __debugbreak();
        }
    });
}

void App::OnLaunched(Microsoft::UI::Xaml::LaunchActivatedEventArgs const&) {
    // Программа живёт в трее: закрытие последнего окна не должно завершать процесс.
    DispatcherShutdownMode(Microsoft::UI::Xaml::DispatcherShutdownMode::OnExplicitShutdown);
    // Цвета контрастной темы заданы в Colors.xaml. Без этого WinUI кладёт под каждую подпись свою подложку,
    // и на выбранной кнопке появляется чёрный прямоугольник.
    HighContrastAdjustment(Microsoft::UI::Xaml::ApplicationHighContrastAdjustment::None);
    try {
        sk::app().start(sk::createWindowHost(), atLogin_);
    } catch (const hresult_error& e) {
        reportFailure("app.launch", e.code(), e.message());
        throw;
    }
}

}  // namespace winrt::Shtrihkadr::implementation
