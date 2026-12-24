#pragma once
// Переход клавиатуры между холстом и палитрой по F6: окна не видны в Alt+Tab, поэтому ищутся по заголовку.
#include <windows.h>

#include <iterator>
#include <string_view>

namespace sk {

inline constexpr wchar_t kInkCanvasTitle[] = L"Штрихкадр · Рисунки";
inline constexpr wchar_t kPaletteTitle[] = L"Штрихкадр · Палитра";

inline bool isOwnWindow(HWND window, const wchar_t* title) {
    if (!window || GetWindowThreadProcessId(window, nullptr) != GetCurrentThreadId()) return false;
    wchar_t text[64]{};
    GetWindowTextW(window, text, static_cast<int>(std::size(text)));
    return std::wstring_view{text} == title;
}

inline void focusOwnWindow(const wchar_t* title) {
    EnumThreadWindows(
        GetCurrentThreadId(),
        [](HWND window, LPARAM wanted) -> BOOL {
            wchar_t text[64]{};
            GetWindowTextW(window, text, static_cast<int>(std::size(text)));
            if (!IsWindowVisible(window) || std::wstring_view{text} != reinterpret_cast<const wchar_t*>(wanted))
                return TRUE;
            SetForegroundWindow(window);
            SetFocus(window);
            return FALSE;
        },
        reinterpret_cast<LPARAM>(title));
}

}  // namespace sk
