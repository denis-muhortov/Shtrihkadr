#include "pch.h"
#include "standard_window.h"

#include <commctrl.h>
#include <dwmapi.h>

#include "../../core/ui/panel_layout.h"
#include "../../engine/platform/monitors.h"
#include "../model/app_controller.h"
#include "../resource_ids.h"
#include "capture_guard.h"
#include "floating_window.h"

namespace sk {
namespace {

namespace mux = winrt::Microsoft::UI::Xaml;
constexpr UINT_PTR kSubclass = 2;

}  // namespace

ThemeLink::ThemeLink(mux::FrameworkElement const& root, std::function<void()> changed) {
    token_ = app().subscribe([weak = winrt::make_weak(root), changed = std::move(changed)](AppChange change) {
        if (!has(change, AppChange::Theme)) return;
        const auto element = weak.get();
        if (!element) return;
        element.RequestedTheme(app().state().darkTheme ? mux::ElementTheme::Dark : mux::ElementTheme::Light);
        if (changed) changed();
    });
}

ThemeLink::~ThemeLink() { app().unsubscribe(token_); }

StandardWindow::StandardWindow(mux::Window const& window, std::wstring_view title, Options options)
    : window_(window), hwnd_(windowHandle(window)), options_(options) {
    window_.Title(winrt::hstring{title});
    const auto presenter =
        window_.AppWindow().Presenter().as<winrt::Microsoft::UI::Windowing::OverlappedPresenter>();
    presenter.IsResizable(options_.resizable);
    presenter.IsMaximizable(options_.resizable);
    const auto module = GetModuleHandleW(nullptr);
    for (const auto& [kind, metric] : {std::pair{ICON_SMALL, SM_CXSMICON}, std::pair{ICON_BIG, SM_CXICON}}) {
        const int side = GetSystemMetrics(metric);
        SendMessageW(hwnd_, WM_SETICON, static_cast<WPARAM>(kind),
                     reinterpret_cast<LPARAM>(LoadImageW(module, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, side, side,
                                                         LR_SHARED)));
    }
    SetWindowSubclass(hwnd_, &StandardWindow::proc, kSubclass, reinterpret_cast<DWORD_PTR>(this));
    CaptureGuard::protect(hwnd_);
    token_ = app().subscribe([this](AppChange change) { if (has(change, AppChange::Theme)) paintTitleBar(); });
}

StandardWindow::~StandardWindow() {
    app().unsubscribe(token_);
    if (IsWindow(hwnd_)) RemoveWindowSubclass(hwnd_, &StandardWindow::proc, kSubclass);
}

void StandardWindow::paintTitleBar() {
    const BOOL dark = app().state().darkTheme;
    DwmSetWindowAttribute(hwnd_, 20, &dark, sizeof(dark));  // DWMWA_USE_IMMERSIVE_DARK_MODE
}

void StandardWindow::show(bool activate) {
    if (!placed_) {
        placed_ = true;
        const auto areas = monitorAreas(enumerateMonitors());
        const RectI panel = app().windows().panelRect();
        const MonitorArea* area = panel.empty() ? primaryMonitor(areas)
                                                : monitorAt(areas, {panel.x + panel.w / 2, panel.y + panel.h / 2});
        if (area) {
            // Окно могло появиться на мониторе с другим масштабом: сначала перенос, затем размер.
            SetWindowPos(hwnd_, nullptr, area->work.x, area->work.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            const int w = std::min(toPhysical(options_.size.w, area->dpi), area->work.w);
            const int h = std::min(toPhysical(options_.size.h, area->dpi), area->work.h);
            SetWindowPos(hwnd_, nullptr, area->work.x + (area->work.w - w) / 2, area->work.y + (area->work.h - h) / 2,
                         w, h, SWP_NOZORDER | SWP_NOACTIVATE);
        }
    }
    CaptureGuard::protect(hwnd_);
    if (!activate) {
        if (IsIconic(hwnd_)) ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
        else window_.AppWindow().Show(false);
        // Без фокуса окно осталось бы позади активной программы: поднимаем, не делая «поверх всех».
        for (const HWND order : {HWND_TOPMOST, HWND_NOTOPMOST})
            SetWindowPos(hwnd_, order, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        return;
    }
    window_.Activate();
    if (IsIconic(hwnd_)) ShowWindow(hwnd_, SW_RESTORE);
    SetForegroundWindow(hwnd_);
}

void StandardWindow::hide() { window_.AppWindow().Hide(); }

LRESULT CALLBACK StandardWindow::proc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR,
                                      DWORD_PTR data) {
    auto* self = reinterpret_cast<StandardWindow*>(data);
    switch (message) {
    case WM_GETMINMAXINFO: {
        const LRESULT result = DefSubclassProc(hwnd, message, wParam, lParam);
        auto* info = reinterpret_cast<MINMAXINFO*>(lParam);
        const unsigned dpi = GetDpiForWindow(hwnd);
        info->ptMinTrackSize = {toPhysical(self->options_.minimum.w, dpi), toPhysical(self->options_.minimum.h, dpi)};
        return result;
    }
    case WM_CLOSE:
        // Уничтожать окно WinUI нельзя: закрытие последнего завершило бы приложение, живущее в трее.
        if (!self->closing || self->closing()) self->hide();
        return 0;
    case WM_NCDESTROY:
        RemoveWindowSubclass(hwnd, &StandardWindow::proc, kSubclass);
        break;
    default:
        break;
    }
    return DefSubclassProc(hwnd, message, wParam, lParam);
}

}  // namespace sk
