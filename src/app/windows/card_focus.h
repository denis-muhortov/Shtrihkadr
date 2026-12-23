#pragma once
#include <windows.h>

#include <string_view>

namespace sk {

// Заголовок окна карточек. Окно не видно в Alt+Tab, поэтому с клавиатуры в него ведёт F6 с панели.
inline constexpr wchar_t kCardsWindowTitle[] = L"Штрихкадр · Сообщения";

inline void focusCards() {
    EnumThreadWindows(
        GetCurrentThreadId(),
        [](HWND window, LPARAM) -> BOOL {
            wchar_t title[64]{};
            GetWindowTextW(window, title, static_cast<int>(std::size(title)));
            if (std::wstring_view{title} != kCardsWindowTitle || !IsWindowVisible(window)) return TRUE;
            SetForegroundWindow(window);
            return FALSE;
        },
        0);
}

}  // namespace sk
