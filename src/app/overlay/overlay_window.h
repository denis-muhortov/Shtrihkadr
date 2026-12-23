#pragma once
#include "../../engine/capture/graphics_device.h"

#include <dcomp.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace sk {

// Общее устройство Direct2D всех наложений; после потери создаётся заново. nullptr — не удалось.
std::shared_ptr<GraphicsDevice> overlayDevice();

struct OverlayFrame {
    ID2D1DeviceContext5& context;  // единицы — физические пиксели окна
    const GraphicsDevice& device;
    SizeI size;
};

// Окно поверх рабочего стола с прозрачным фоном: DirectComposition + Direct2D.
// Рисует только по требованию, не попадает в захват, не активируется само.
class OverlayWindow {
public:
    using Handler = std::function<std::optional<LRESULT>(UINT, WPARAM, LPARAM)>;
    using Painter = std::function<void(const OverlayFrame&)>;
    struct Options {
        DWORD exStyle = 0;  // сверх обязательных: WS_EX_TOPMOST, WS_EX_NOACTIVATE
        const wchar_t* title = L"";
        RectI bounds;
        bool clickThrough = false;
    };

    static std::unique_ptr<OverlayWindow> create(const Options& options, Handler handler, Painter painter);
    ~OverlayWindow();
    OverlayWindow(const OverlayWindow&) = delete;
    OverlayWindow& operator=(const OverlayWindow&) = delete;

    HWND hwnd() const { return hwnd_; }
    bool visible() const { return ::IsWindowVisible(hwnd_) != FALSE; }
    void invalidate() { ::InvalidateRect(hwnd_, nullptr, FALSE); }
    void setClickThrough(bool on);
    void setTitle(const std::wstring& title);  // имя для экранного диктора с уведомлением об изменении

private:
    OverlayWindow(Handler handler, Painter painter);
    static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle(UINT message, WPARAM wParam, LPARAM lParam);
    void render();
    bool ensureSurface(SizeI size);
    void releaseSurface();

    HWND hwnd_ = nullptr;
    Handler handler_;
    Painter painter_;
    std::shared_ptr<GraphicsDevice> device_;
    winrt::com_ptr<ID2D1DeviceContext5> context_;
    winrt::com_ptr<IDXGISwapChain1> swapChain_;
    winrt::com_ptr<IDCompositionDevice> composition_;
    winrt::com_ptr<IDCompositionTarget> target_;
    winrt::com_ptr<IDCompositionVisual> visual_;
    SizeI surfaceSize_;
    int failures_ = 0;
    std::wstring title_;
};

}  // namespace sk
