#include "pch.h"
#include "floating_window.h"

#include <DispatcherQueue.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <microsoft.ui.xaml.window.h>

#include <cmath>

#include "../../engine/platform/journal.h"
#include "capture_guard.h"

namespace sk {
namespace {

namespace mux = winrt::Microsoft::UI::Xaml;
namespace wuc = winrt::Windows::UI::Composition;

// Публичного прозрачного фона в WinUI 3 нет: подставляем прозрачную кисть системной композиции.
struct TransparentBackdrop : mux::Media::SystemBackdropT<TransparentBackdrop> {
    void OnTargetConnected(winrt::Microsoft::UI::Composition::ICompositionSupportsSystemBackdrop const& target,
                           mux::XamlRoot const& root) {
        mux::Media::SystemBackdropT<TransparentBackdrop>::OnTargetConnected(target, root);
        target.SystemBackdrop(compositor().CreateColorBrush(winrt::Windows::UI::Color{0, 0, 0, 0}));
    }
    void OnTargetDisconnected(winrt::Microsoft::UI::Composition::ICompositionSupportsSystemBackdrop const& target) {
        mux::Media::SystemBackdropT<TransparentBackdrop>::OnTargetDisconnected(target);
        target.SystemBackdrop(nullptr);
    }

private:
    static wuc::Compositor compositor() {
        static winrt::Windows::System::DispatcherQueueController controller{nullptr};
        static wuc::Compositor instance{nullptr};
        if (!instance) {
            if (!winrt::Windows::System::DispatcherQueue::GetForCurrentThread()) {
                const DispatcherQueueOptions options{sizeof(options), DQTYPE_THREAD_CURRENT, DQTAT_COM_STA};
                winrt::check_hresult(CreateDispatcherQueueController(
                    options, reinterpret_cast<ABI::Windows::System::IDispatcherQueueController**>(
                                 winrt::put_abi(controller))));
            }
            instance = wuc::Compositor();
        }
        return instance;
    }
};

constexpr UINT_PTR kSubclass = 1;
constexpr int kRegains = 3;  // столько раз подряд возвращаем порядок: спорить с другой программой без конца нельзя
constexpr ULONGLONG kRegainRest = 5000;  // мс; дольше держался — потеря уже не подряд

UINT regainMessage() {
    static const UINT id = RegisterWindowMessageW(L"Shtrihkadr.RegainOrder");
    return id;
}

}  // namespace

HWND windowHandle(mux::Window const& window) {
    HWND hwnd = nullptr;
    winrt::check_hresult(window.as<::IWindowNative>()->get_WindowHandle(&hwnd));
    return hwnd;
}

FloatingWindow::FloatingWindow(mux::Window const& window, Options options)
    : window_(window), hwnd_(windowHandle(window)), options_(options) {
    window_.SystemBackdrop(winrt::make<TransparentBackdrop>());
    const auto appWindow = window_.AppWindow();
    const auto presenter = appWindow.Presenter().as<winrt::Microsoft::UI::Windowing::OverlappedPresenter>();
    presenter.SetBorderAndTitleBar(false, false);
    presenter.IsResizable(false);
    presenter.IsMaximizable(false);
    presenter.IsMinimizable(false);
    presenter.IsAlwaysOnTop(options_.topmost);
    appWindow.IsShownInSwitchers(false);

    SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, GetWindowLongPtrW(hwnd_, GWL_EXSTYLE) | WS_EX_TOOLWINDOW);
    // На Windows 11 система добавляет своё скругление и рамку: они спорят с нашими.
    const int corner = 1;               // DWMWCP_DONOTROUND
    const COLORREF noBorder = 0xFFFFFFFE;  // DWMWA_COLOR_NONE
    DwmSetWindowAttribute(hwnd_, 33, &corner, sizeof(corner));
    DwmSetWindowAttribute(hwnd_, 34, &noBorder, sizeof(noBorder));

    SetWindowSubclass(hwnd_, &FloatingWindow::proc, kSubclass, reinterpret_cast<DWORD_PTR>(this));
    // Рамка пересчитывается уже нашим WM_NCCALCSIZE.
    SetWindowPos(hwnd_, nullptr, 0, 0, 0, 0,
                 SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    configureDwm();
    CaptureGuard::protect(hwnd_);
}

FloatingWindow::~FloatingWindow() {
    if (IsWindow(hwnd_)) RemoveWindowSubclass(hwnd_, &FloatingWindow::proc, kSubclass);
}

void FloatingWindow::configureDwm() {
    const MARGINS margins{};
    DwmExtendFrameIntoClientArea(hwnd_, &margins);
    const HRGN empty = CreateRectRgn(-2, -2, -1, -1);
    const DWM_BLURBEHIND blur{DWM_BB_ENABLE | DWM_BB_BLURREGION, TRUE, empty, FALSE};
    DwmEnableBlurBehindWindow(hwnd_, &blur);
    DeleteObject(empty);
}

unsigned FloatingWindow::dpi() const { return GetDpiForWindow(hwnd_); }
bool FloatingWindow::visible() const { return IsWindowVisible(hwnd_) != FALSE; }

SizeI FloatingWindow::measure(mux::FrameworkElement const& root) const {
    root.Measure({INFINITY, INFINITY});
    const auto size = root.DesiredSize();
    return {static_cast<int>(std::ceil(size.Width)), static_cast<int>(std::ceil(size.Height))};
}

void FloatingWindow::place(const RectI& card) {
    const int shadow = toPhysical(options_.shadow, dpi());
    const RectI outer = card.inflate(shadow);
    SetWindowPos(hwnd_, nullptr, outer.x, outer.y, outer.w, outer.h, SWP_NOZORDER | SWP_NOACTIVATE);
    updateRegion();
}

RectI FloatingWindow::card() const {
    RECT r{};
    GetWindowRect(hwnd_, &r);
    return RectI::fromEdges(r.left, r.top, r.right, r.bottom).inflate(-toPhysical(options_.shadow, dpi()));
}

// Регион обрезает углы, чтобы щелчки за скруглением уходили окну под панелью. Он проходит по краю
// тени, поэтому его ступенчатый край не виден.
void FloatingWindow::updateRegion() {
    RECT r{};
    GetWindowRect(hwnd_, &r);
    const int radius = toPhysical(options_.radius + options_.shadow, dpi()) * 2;
    const HRGN region = CreateRoundRectRgn(0, 0, r.right - r.left + 1, r.bottom - r.top + 1, radius, radius);
    if (!clip_.empty()) {
        const HRGN inside = CreateRectRgn(clip_.x - r.left, clip_.y - r.top, clip_.right() - r.left, clip_.bottom() - r.top);
        CombineRgn(region, region, inside, RGN_AND);
        DeleteObject(inside);
    }
    SetWindowRgn(hwnd_, region, TRUE);
}

void FloatingWindow::clip(const RectI& bounds) {
    if (clip_ == bounds) return;
    clip_ = bounds;
    updateRegion();
}

void FloatingWindow::show(bool activate) {
    CaptureGuard::protect(hwnd_);
    window_.AppWindow().Show(activate);
    if (activate) SetForegroundWindow(hwnd_);
    setTopmost(options_.topmost);
}

void FloatingWindow::hide() { window_.AppWindow().Hide(); }

bool FloatingWindow::onTop() const { return (GetWindowLongPtrW(hwnd_, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0; }

void FloatingWindow::setTopmost(bool on) {
    options_.topmost = on;
    regained_ = 0;
    order();
}

// Порядком окна ведает и OverlappedPresenter. В 1.1.0 признак меняли только через SetWindowPos, и после второго
// сворачивания язычок оставался без него, под чужим окном. Теперь сначала презентер, а SetWindowPos ещё и поднимает
// окно среди таких же. Что вышло на деле, проверяется по стилю окна.
void FloatingWindow::order() {
    using winrt::Microsoft::UI::Windowing::OverlappedPresenter;
    const bool on = options_.topmost;
    const auto place = [this, on] {
        SetWindowPos(hwnd_, on ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    };
    ordering_ = true;
    try {
        const auto presenter = window_.AppWindow().Presenter().try_as<OverlappedPresenter>();
        if (presenter && presenter.IsAlwaysOnTop() != on) presenter.IsAlwaysOnTop(on);
        place();
        if (presenter && onTop() != on) {
            // Презентер помнит нужное значение, а у окна его нет: одно присваивание он пропустил бы.
            presenter.IsAlwaysOnTop(!on);
            presenter.IsAlwaysOnTop(on);
            place();
        }
    } catch (const winrt::hresult_error&) {
        place();  // окно закрывается, презентера уже нет
    }
    ordering_ = false;
    if (onTop() == on) return;
    journal("window.order", on ? "topmost refused" : "normal refused");
    watchOrder();  // отказ мог быть минутным: ещё попытка, когда текущее сообщение обработано
}

// Признак могут снять и потом. Возвращаем отложенно: внутри перестановки окон менять порядок нельзя.
void FloatingWindow::watchOrder() {
    if (ordering_ || regaining_ || !options_.topmost || onTop()) return;
    // Предел считает потери подряд: через час записи признак вернётся так же, как в первую минуту.
    if (GetTickCount64() - lastRegain_ > kRegainRest) regained_ = 0;
    if (regained_ >= kRegains) return;
    regaining_ = PostMessageW(hwnd_, regainMessage(), 0, 0) != FALSE;
}

void FloatingWindow::regainOrder() {
    regaining_ = false;
    if (!options_.topmost || onTop()) return;
    ++regained_;
    lastRegain_ = GetTickCount64();
    journal("window.order", "topmost lost");
    order();
}

LRESULT CALLBACK FloatingWindow::proc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR,
                                      DWORD_PTR data) {
    auto* self = reinterpret_cast<FloatingWindow*>(data);
    if (message == regainMessage()) {
        self->regainOrder();
        return 0;
    }
    switch (message) {
    // Без заголовка у окна остаётся системная рамка в 3 пикселя: она отнимала бы место у карточки,
    // а с регионом ещё и рисовалась белым. Содержимое занимает всё окно, рисовать вокруг нечего.
    case WM_NCCALCSIZE:
        return 0;
    case WM_NCPAINT:
        return 0;
    case WM_NCACTIVATE:
        return DefSubclassProc(hwnd, message, wParam, -1);  // -1: состояние меняется без перерисовки рамки
    case WM_ERASEBKGND: {
        // Чёрный цвет GDI при включённом размытии DWM означает нулевую альфу.
        RECT r{};
        GetClientRect(hwnd, &r);
        FillRect(reinterpret_cast<HDC>(wParam), &r, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        return 1;
    }
    case WM_DWMCOMPOSITIONCHANGED:
        self->configureDwm();
        break;
    case WM_MOUSEACTIVATE:
        if (!self->options_.activateOnClick) return MA_NOACTIVATE;
        break;
    case WM_ACTIVATE:
        if (LOWORD(wParam) == WA_INACTIVE && self->deactivated) self->deactivated();
        break;
    case WM_DPICHANGED: {
        const LRESULT result = DefSubclassProc(hwnd, message, wParam, lParam);
        self->updateRegion();
        if (self->dpiChanged) self->dpiChanged();
        return result;
    }
    case WM_WINDOWPOSCHANGED: {
        const LRESULT result = DefSubclassProc(hwnd, message, wParam, lParam);
        self->watchOrder();
        return result;
    }
    case WM_CLOSE:
        if (self->closeRequested) {
            self->closeRequested();
            return 0;
        }
        break;
    case WM_NCDESTROY:
        RemoveWindowSubclass(hwnd, &FloatingWindow::proc, kSubclass);
        break;
    default:
        break;
    }
    return DefSubclassProc(hwnd, message, wParam, lParam);
}

}  // namespace sk
