#pragma once
#include <functional>

#include "../../core/geometry/geometry.h"

namespace sk {

// Безрамочное окно WinUI со своим скруглением: панель, карточки, палитра.
// Фон окна прозрачен, вокруг карточки оставлено поле под мягкую тень.
class FloatingWindow {
public:
    struct Options {
        bool topmost = true;
        bool activateOnClick = true;  // false — щелчок мышью не отбирает фокус у демонстрируемой программы
        double shadow = 12;           // логическое поле под тень со всех сторон
        double radius = 18;
    };

    FloatingWindow(winrt::Microsoft::UI::Xaml::Window const& window, Options options);
    ~FloatingWindow();
    FloatingWindow(const FloatingWindow&) = delete;
    FloatingWindow& operator=(const FloatingWindow&) = delete;

    HWND hwnd() const { return hwnd_; }
    unsigned dpi() const;
    bool visible() const;

    // Размер карточки по содержимому, без поля тени, в логических пикселях.
    SizeI measure(winrt::Microsoft::UI::Xaml::FrameworkElement const& root) const;
    // Положение видимой карточки в физических пикселях; поле тени добавляется само.
    void place(const RectI& card);
    RectI card() const;
    // Окно не выходит за эту границу даже полем тени; пусто — без ограничения.
    void clip(const RectI& bounds);

    void show(bool activate);
    void hide();
    void setTopmost(bool on);

    std::function<void()> dpiChanged;
    std::function<void()> deactivated;
    std::function<void()> closeRequested;  // Alt+F4 и системное закрытие; окно при этом не уничтожается

private:
    static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    void configureDwm();
    void updateRegion();

    winrt::Microsoft::UI::Xaml::Window window_;
    HWND hwnd_ = nullptr;
    Options options_;
    RectI clip_;
};

HWND windowHandle(winrt::Microsoft::UI::Xaml::Window const& window);

}  // namespace sk
