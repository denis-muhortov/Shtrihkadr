#include "ink_canvas.h"

#include <string_view>
#include <utility>

#include "ink_focus.h"

namespace sk {
namespace {

constexpr UINT_PTR kTimer = 1;
constexpr UINT kFollowMs = 40;
constexpr int kDisplayPoll = 12;  // монитор и область перечитываются реже: это перечисление дисплеев
constexpr const wchar_t* kNonRude = L"NonRudeHWND";  // холст во весь экран не «полноэкранное приложение»

bool topmost(HWND window) { return (::GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0; }

// Своя плавающая панель, палитра, карточка или меню: холст всегда под ними.
bool ownFloating(HWND window) {
    if (!::IsWindowVisible(window) || ::GetWindowThreadProcessId(window, nullptr) != ::GetCurrentThreadId())
        return false;
    wchar_t name[64]{};
    ::GetClassNameW(window, name, 64);
    return std::wstring_view{name} != L"Shtrihkadr.Overlay";
}

}  // namespace

std::unique_ptr<InkCanvas> InkCanvas::create(Callbacks callbacks) {
    std::unique_ptr<InkCanvas> canvas(new InkCanvas(std::move(callbacks)));
    InkCanvas* self = canvas.get();
    OverlayWindow::Options options;
    options.title = kInkCanvasTitle;
    options.bounds = {0, 0, 1, 1};
    options.clickThrough = true;
    canvas->window_ = OverlayWindow::create(
        options, [self](UINT m, WPARAM w, LPARAM l) { return self->handle(m, w, l); },
        [self](const OverlayFrame& frame) { self->callbacks_.paint(frame); });
    if (!canvas->window_) return nullptr;
    ::SetPropW(canvas->hwnd(), kNonRude, reinterpret_cast<HANDLE>(1));
    return canvas;
}

InkCanvas::~InkCanvas() {
    if (!window_) return;
    ::KillTimer(hwnd(), kTimer);
    ::RemovePropW(hwnd(), kNonRude);
    window_.reset();
}

void InkCanvas::setTarget(const CaptureTarget& target) {
    target_ = target;
    skipped_ = 0;
    locate();
    apply();
}

void InkCanvas::update(bool wanted, bool interactive) {
    if (wanted == wanted_ && interactive == interactive_) return;  // не перечитывать источник на каждом штрихе
    wanted_ = wanted;
    interactive_ = interactive;
    window_->setClickThrough(!interactive);
    if (wanted) ::SetTimer(hwnd(), kTimer, kFollowMs, nullptr);
    else ::KillTimer(hwnd(), kTimer);
    if (wanted) locate();
    apply();
}

void InkCanvas::setPassthrough(bool on) { window_->setClickThrough(on || !interactive_); }

void InkCanvas::locate() {
    const TargetState state = inspectTarget(target_);
    available_ = state.status == TargetStatus::Ready && !state.desktop.empty();
    if (!available_) return;
    bounds_ = state.desktop;
    scale_ = static_cast<float>(state.geometry.dpi) / 96.0f;
}

void InkCanvas::apply() {
    if (!wanted_ || !available_) {
        if (visible()) ::ShowWindow(hwnd(), SW_HIDE);
        return;
    }
    const bool appearing = !visible();
    if (!appearing && bounds_ == placed_) return;
    placed_ = bounds_;
    ::SetWindowPos(hwnd(), nullptr, bounds_.x, bounds_.y, bounds_.w, bounds_.h,
                   SWP_NOZORDER | SWP_NOACTIVATE | (appearing ? SWP_SHOWWINDOW : 0u));
    invalidate();
    if (appearing) restack();
}

HWND InkCanvas::anchor() const {
    if (target_.kind == TargetKind::Window) {
        // Сразу над окном-источником: чужие окна поверх него остаются поверх рисунков.
        HWND above = ::GetWindow(target_.window, GW_HWNDPREV);
        if (above == hwnd()) above = ::GetWindow(above, GW_HWNDPREV);
        if (topmost(target_.window)) return above ? above : HWND_TOPMOST;
        return above && !topmost(above) ? above : HWND_TOP;
    }
    HWND floor = nullptr;
    for (HWND w = ::GetTopWindow(nullptr); w && topmost(w); w = ::GetWindow(w, GW_HWNDNEXT))
        if (ownFloating(w)) floor = w;
    return floor ? floor : HWND_TOPMOST;
}

void InkCanvas::order(HWND after) {
    ordering_ = true;
    ::SetWindowPos(hwnd(), after, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    ordering_ = false;
}

void InkCanvas::restack() {
    if (!visible()) return;
    if (target_.kind == TargetKind::Window) {
        if (!::IsWindow(target_.window)) return;
        const bool top = topmost(target_.window);
        if (::GetWindow(target_.window, GW_HWNDPREV) == hwnd() && topmost(hwnd()) == top) return;
        if (topmost(hwnd()) != top) order(top ? HWND_TOPMOST : HWND_NOTOPMOST);
        order(anchor());
        return;
    }
    bool below = topmost(hwnd());
    bool seen = false;
    for (HWND w = ::GetTopWindow(nullptr); below && w && topmost(w); w = ::GetWindow(w, GW_HWNDNEXT)) {
        if (w == hwnd()) seen = true;
        else if (seen && ownFloating(w)) below = false;  // наше окно оказалось под холстом
    }
    if (below) return;
    if (!topmost(hwnd())) order(HWND_TOPMOST);
    order(anchor());
}

void InkCanvas::takeFocus() {
    if (!visible()) return;
    if (target_.kind == TargetKind::Window && ::IsWindow(target_.window) && !::IsIconic(target_.window))
        ::SetForegroundWindow(target_.window);
    ::SetForegroundWindow(hwnd());
    ::SetFocus(hwnd());
    restack();
}

RectI InkCanvas::visibleArea() const {
    const RECT bounds = toRECT(bounds_);
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (!::GetMonitorInfoW(::MonitorFromRect(&bounds, MONITOR_DEFAULTTONEAREST), &info))
        return {0, 0, bounds_.w, bounds_.h};
    const RectI part = intersect(bounds_, toRect(info.rcWork));
    if (part.empty()) return {0, 0, bounds_.w, bounds_.h};
    return part.offset(-bounds_.x, -bounds_.y);
}

std::optional<LRESULT> InkCanvas::handle(UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_TIMER && wParam == kTimer) {
        if (target_.kind == TargetKind::Window || ++skipped_ >= kDisplayPoll) {
            skipped_ = 0;
            locate();
            apply();
        }
        restack();
        if (callbacks_.tick) callbacks_.tick();
        return 0;
    }
    if (message == WM_WINDOWPOSCHANGING && !ordering_) {
        // Активация щелчком поднимает окно на самый верх: возвращаем на своё место.
        auto* position = reinterpret_cast<WINDOWPOS*>(lParam);
        if ((position->flags & SWP_NOZORDER) == 0 && visible()) {
            const HWND after = anchor();
            if (after != HWND_TOP && after != HWND_TOPMOST) position->hwndInsertAfter = after;
        }
        return std::nullopt;
    }
    return callbacks_.message ? callbacks_.message(message, wParam, lParam) : std::nullopt;
}

}  // namespace sk
