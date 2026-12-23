#pragma once
#include <functional>

#include "../../core/geometry/geometry.h"

namespace sk {

// Тема содержимого окна следует настройке приложения. Держать полем окна, пока живёт его корень.
class ThemeLink {
public:
    // changed вызывается после смены темы: для кистей, взятых из кода.
    explicit ThemeLink(winrt::Microsoft::UI::Xaml::FrameworkElement const& root, std::function<void()> changed = {});
    ~ThemeLink();
    ThemeLink(const ThemeLink&) = delete;
    ThemeLink& operator=(const ThemeLink&) = delete;

private:
    int token_ = 0;
};

// Обычное окно с системным заголовком: настройки, история, справка, редакторы. Открывается на мониторе
// панели, исключено из захвата, закрытие прячет окно либо спрашивает closing.
class StandardWindow {
public:
    struct Options {
        SizeI size{880, 640};     // логические пиксели
        SizeI minimum{560, 420};
        bool resizable = true;
    };
    StandardWindow(winrt::Microsoft::UI::Xaml::Window const& window, std::wstring_view title, Options options);
    ~StandardWindow();
    StandardWindow(const StandardWindow&) = delete;
    StandardWindow& operator=(const StandardWindow&) = delete;

    HWND hwnd() const { return hwnd_; }
    bool visible() const { return IsWindowVisible(hwnd_) != FALSE; }
    // Показать и вывести на передний план. activate == false — только показать, не отбирая фокус.
    void show(bool activate = true);
    void hide();

    std::function<bool()> closing;  // false — окно остаётся открытым; пусто — скрыть

private:
    static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    void paintTitleBar();

    winrt::Microsoft::UI::Xaml::Window window_;
    HWND hwnd_ = nullptr;
    Options options_;
    bool placed_ = false;
    int token_ = 0;
};

}  // namespace sk
