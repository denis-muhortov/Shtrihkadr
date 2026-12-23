#include "../../engine/platform/win.h"

#include "region_identify.h"

#include <string>

#include "../../engine/platform/monitors.h"
#include "../model/app_controller.h"
#include "overlay_draw.h"

namespace sk {
namespace {

constexpr UINT_PTR kTimer = 1;
constexpr UINT kShowMs = 1500;

void paintNumber(const OverlayFrame& frame, const MonitorInfo& monitor) {
    const float s = static_cast<float>(monitor.dpi) / 96.0f;
    const AppState& state = app().state();
    const OverlayColors colors = overlayColors(state.darkTheme, state.highContrast);
    const float w = static_cast<float>(frame.size.w), h = static_cast<float>(frame.size.h);
    const D2D1_RECT_F card = D2D1::RectF(s, s, w - s, h - s);
    fillRounded(frame.context, card, 18 * s, colors.surface);
    strokeRounded(frame.context, card, 18 * s, colors.stroke, 2 * s);
    IDWriteFactory5& dwrite = *frame.device.dwrite;
    drawLabel(frame.context, dwrite, std::to_wstring(monitor.number), D2D1::RectF(0, 8 * s, w, h - 44 * s),
              {96 * s, DWRITE_FONT_WEIGHT_BOLD}, colors.text);
    std::wstring caption = L"Экран " + std::to_wstring(monitor.number);
    if (monitor.primary) caption += L" · Основной";
    drawLabel(frame.context, dwrite, caption, D2D1::RectF(0, h - 48 * s, w, h - 16 * s), {16 * s},
              colors.secondary);
}

}  // namespace

void MonitorNumbers::show() {
    windows_.clear();
    const int generation = ++generation_;
    for (const MonitorInfo& monitor : enumerateMonitors()) {
        const int w = toPhysical(240, monitor.dpi), h = toPhysical(180, monitor.dpi);
        const std::wstring title = L"Экран " + std::to_wstring(monitor.number);
        OverlayWindow::Options options;
        options.exStyle = WS_EX_TOPMOST | WS_EX_NOACTIVATE;
        options.title = title.c_str();
        options.bounds = {monitor.bounds.x + (monitor.bounds.w - w) / 2,
                          monitor.bounds.y + (monitor.bounds.h - h) / 2, w, h};
        options.clickThrough = true;
        auto window = OverlayWindow::create(
            options,
            [this, generation](UINT message, WPARAM wParam, LPARAM) -> std::optional<LRESULT> {
                if (message != WM_TIMER || wParam != kTimer) return std::nullopt;
                // Окна разрушаются после выхода из их процедуры.
                app().post([this, generation] {
                    if (generation == generation_) windows_.clear();
                });
                return 0;
            },
            [monitor](const OverlayFrame& frame) { paintNumber(frame, monitor); });
        if (!window) continue;
        ::SetWindowPos(window->hwnd(), HWND_TOPMOST, 0, 0, 0, 0,
                       SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        ::NotifyWinEvent(EVENT_OBJECT_SHOW, window->hwnd(), OBJID_WINDOW, CHILDID_SELF);
        windows_.push_back(std::move(window));
    }
    if (!windows_.empty()) ::SetTimer(windows_.front()->hwnd(), kTimer, kShowMs, nullptr);
}

}  // namespace sk
