#include "plain_window.h"

#include <algorithm>
#include <new>
#include <utility>

#include "../shell/capture_guard.h"

namespace sk {
namespace {

constexpr UINT_PTR kFade = 1;
constexpr UINT kFadeStep = 15;

void registerClass(const wchar_t* name, WNDPROC proc) {
    const HINSTANCE instance = ::GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    if (::GetClassInfoExW(instance, name, &wc)) return;
    wc.lpfnWndProc = proc;
    wc.hInstance = instance;
    wc.lpszClassName = name;
    wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
    ::RegisterClassExW(&wc);
}

}  // namespace

PlainWindow::PlainWindow(Painter painter) : painter_(std::move(painter)) {}

std::unique_ptr<PlainWindow> PlainWindow::create(const Options& options, Painter painter) {
    registerClass(options.className, &PlainWindow::proc);
    std::unique_ptr<PlainWindow> window(new PlainWindow(std::move(painter)));
    // Многослойность нужна, чтобы WS_EX_TRANSPARENT пропускал мышь и в чужие процессы.
    DWORD style = WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED | WS_EX_TRANSPARENT;
    if (options.topmost) style |= WS_EX_TOPMOST;
    const HWND hwnd = ::CreateWindowExW(style, options.className, options.title, WS_POPUP, 0, 0, 1, 1, nullptr,
                                        nullptr, ::GetModuleHandleW(nullptr), nullptr);
    if (!hwnd) return nullptr;
    window->hwnd_ = hwnd;
    window->title_ = options.title;
    ::SetLayeredWindowAttributes(hwnd, 0, window->alpha_, LWA_ALPHA);
    ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(window.get()));
    window->hidden_ = CaptureGuard::protect(hwnd);
    return window;
}

PlainWindow::~PlainWindow() {
    if (hwnd_) {
        ::SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
        ::DestroyWindow(hwnd_);
    }
}

void PlainWindow::place(const RectI& bounds, HWND after) {
    ::SetWindowPos(hwnd_, after, bounds.x, bounds.y, bounds.w, bounds.h, SWP_NOACTIVATE | SWP_NOOWNERZORDER);
}

void PlainWindow::move(const RectI& bounds) {
    ::SetWindowPos(hwnd_, nullptr, bounds.x, bounds.y, bounds.w, bounds.h, SWP_NOACTIVATE | SWP_NOZORDER);
}

void PlainWindow::show() { ::ShowWindow(hwnd_, SW_SHOWNOACTIVATE); }

void PlainWindow::hide() {
    ::KillTimer(hwnd_, kFade);
    ::ShowWindow(hwnd_, SW_HIDE);
}

void PlainWindow::setAlpha(BYTE alpha) {
    ::KillTimer(hwnd_, kFade);
    alpha_ = alpha;
    ::SetLayeredWindowAttributes(hwnd_, 0, alpha_, LWA_ALPHA);
}

void PlainWindow::fadeTo(BYTE alpha, int ms) {
    if (ms <= 0 || alpha == alpha_ || !visible()) {
        setAlpha(alpha);
        if (alpha == 0) hide();
        return;
    }
    fadeFrom_ = alpha_;
    fadeGoal_ = alpha;
    fadeStart_ = ::GetTickCount64();
    fadeMs_ = ms;
    // Без таймера окно не должно застрять полупрозрачным.
    if (!::SetTimer(hwnd_, kFade, kFadeStep, nullptr)) fadeTo(alpha, 0);
}

void PlainWindow::fadeStep() {
    const ULONGLONG passed = std::min<ULONGLONG>(::GetTickCount64() - fadeStart_, static_cast<ULONGLONG>(fadeMs_));
    const int part = static_cast<int>(passed);
    alpha_ = static_cast<BYTE>(fadeFrom_ + (fadeGoal_ - fadeFrom_) * part / fadeMs_);
    ::SetLayeredWindowAttributes(hwnd_, 0, alpha_, LWA_ALPHA);
    if (part < fadeMs_) return;
    ::KillTimer(hwnd_, kFade);
    if (fadeGoal_ == 0) ::ShowWindow(hwnd_, SW_HIDE);
}

void PlainWindow::setTitle(const std::wstring& title) {
    if (title == title_) return;
    title_ = title;
    ::SetWindowTextW(hwnd_, title_.c_str());
    ::NotifyWinEvent(EVENT_OBJECT_NAMECHANGE, hwnd_, OBJID_WINDOW, CHILDID_SELF);
}

LRESULT CALLBACK PlainWindow::proc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    auto* self = reinterpret_cast<PlainWindow*>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return ::DefWindowProcW(hwnd, message, wParam, lParam);
    return self->handle(message, wParam, lParam);
}

LRESULT PlainWindow::handle(UINT message, WPARAM wParam, LPARAM lParam) {
    const HWND hwnd = hwnd_;
    switch (message) {
    case WM_NCHITTEST:
        return HTTRANSPARENT;
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_ERASEBKGND:
        return 1;
    case WM_DPICHANGED:
        return 0;  // границы окна задаёт владелец в физических пикселях
    case WM_PAINT:
        paint();
        return 0;
    case WM_TIMER:
        if (wParam != kFade) break;
        fadeStep();
        return 0;
    case WM_NCDESTROY:
        ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        hwnd_ = nullptr;
        break;
    default:
        break;
    }
    return ::DefWindowProcW(hwnd, message, wParam, lParam);
}

// Двойная буферизация: при смене цвета и размера нет мигания.
void PlainWindow::paint() {
    PAINTSTRUCT ps{};
    const HDC screen = ::BeginPaint(hwnd_, &ps);
    if (!screen) return;
    RECT client{};
    ::GetClientRect(hwnd_, &client);
    const SizeI size{client.right, client.bottom};
    const HDC memory = size.empty() ? nullptr : ::CreateCompatibleDC(screen);
    const HBITMAP bitmap = memory ? ::CreateCompatibleBitmap(screen, size.w, size.h) : nullptr;
    if (bitmap && painter_) {
        const HGDIOBJ previous = ::SelectObject(memory, bitmap);
        // Исключение не должно пройти через код Windows.
        try {
            painter_(memory, size);
        } catch (const std::bad_alloc&) {
        }
        ::BitBlt(screen, 0, 0, size.w, size.h, memory, 0, 0, SRCCOPY);
        ::SelectObject(memory, previous);
    }
    if (bitmap) ::DeleteObject(bitmap);
    if (memory) ::DeleteDC(memory);
    ::EndPaint(hwnd_, &ps);
}

}  // namespace sk
