#pragma once
#include <windows.h>

#include <functional>
#include <memory>
#include <string>

#include "../../core/geometry/geometry.h"

namespace sk {

// Простое окно GDI без видеокарты для рамки источника и подсказок: поверх рабочего стола, щелчки проходят
// насквозь, не активируется, по возможности не попадает в захват. Рисует владелец по WM_PAINT.
// Не UpdateLayeredWindow: с ним исключение из захвата ненадёжно.
class PlainWindow {
public:
    using Painter = std::function<void(HDC, SizeI)>;
    struct Options {
        const wchar_t* className = L"Shtrihkadr.Plain";
        const wchar_t* title = L"";
        bool topmost = true;
    };

    static std::unique_ptr<PlainWindow> create(const Options& options, Painter painter);
    ~PlainWindow();
    PlainWindow(const PlainWindow&) = delete;
    PlainWindow& operator=(const PlainWindow&) = delete;

    HWND hwnd() const { return hwnd_; }
    bool hidden() const { return hidden_; }  // исключено из захвата
    bool visible() const { return ::IsWindowVisible(hwnd_) != FALSE; }

    // after — как в SetWindowPos: HWND_TOPMOST, HWND_NOTOPMOST или окно, под которым встать.
    void place(const RectI& bounds, HWND after);
    void move(const RectI& bounds);  // порядок окон не меняется
    void show();
    void hide();
    void setAlpha(BYTE alpha);
    void fadeTo(BYTE alpha, int ms);  // к нулю — в конце прячет окно; ms <= 0 — сразу
    void setTitle(const std::wstring& title);  // имя для экранного диктора с уведомлением об изменении
    void invalidate() { ::InvalidateRect(hwnd_, nullptr, FALSE); }

private:
    explicit PlainWindow(Painter painter);
    static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle(UINT message, WPARAM wParam, LPARAM lParam);
    void paint();
    void fadeStep();

    HWND hwnd_ = nullptr;
    Painter painter_;
    std::wstring title_;
    bool hidden_ = false;
    BYTE alpha_ = 255, fadeFrom_ = 255, fadeGoal_ = 255;
    ULONGLONG fadeStart_ = 0;
    int fadeMs_ = 0;
};

}  // namespace sk
