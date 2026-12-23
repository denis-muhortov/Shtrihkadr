#include "overlay_window.h"

#include <new>
#include <utility>

#include "../shell/capture_guard.h"

namespace sk {
namespace {

constexpr const wchar_t* kClass = L"Shtrihkadr.Overlay";
constexpr int kRenderRetries = 3;  // после потери устройства; дальше ждём следующего запроса

void registerClass(WNDPROC proc) {
    static const bool done = [proc] {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = proc;
        wc.hInstance = ::GetModuleHandleW(nullptr);
        wc.lpszClassName = kClass;
        wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
        return ::RegisterClassExW(&wc) != 0;
    }();
    static_cast<void>(done);
}

}  // namespace

std::shared_ptr<GraphicsDevice> overlayDevice() {
    static std::shared_ptr<GraphicsDevice> shared;
    if (!shared || shared->lost()) {
        auto created = GraphicsDevice::create();
        shared = created ? std::move(*created) : nullptr;
    }
    return shared;
}

OverlayWindow::OverlayWindow(Handler handler, Painter painter)
    : handler_(std::move(handler)), painter_(std::move(painter)) {}

std::unique_ptr<OverlayWindow> OverlayWindow::create(const Options& options, Handler handler, Painter painter) {
    registerClass(&OverlayWindow::proc);
    std::unique_ptr<OverlayWindow> window(new OverlayWindow(std::move(handler), std::move(painter)));
    // Многослойность нужна, чтобы WS_EX_TRANSPARENT пропускал мышь и в чужие процессы.
    DWORD style = options.exStyle | WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_LAYERED;
    if (options.clickThrough) style |= WS_EX_TRANSPARENT | WS_EX_NOACTIVATE;
    const RectI& b = options.bounds;
    const HWND hwnd = ::CreateWindowExW(style, kClass, options.title, WS_POPUP, b.x, b.y, b.w, b.h, nullptr, nullptr,
                                        ::GetModuleHandleW(nullptr), nullptr);
    if (!hwnd) return nullptr;
    window->hwnd_ = hwnd;
    window->title_ = options.title;
    ::SetLayeredWindowAttributes(hwnd, 0, 255, LWA_ALPHA);
    ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(window.get()));
    CaptureGuard::protect(hwnd);
    return window;
}

OverlayWindow::~OverlayWindow() {
    releaseSurface();
    if (hwnd_) {
        ::SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
        ::DestroyWindow(hwnd_);
    }
}

void OverlayWindow::setClickThrough(bool on) {
    const LONG_PTR style = ::GetWindowLongPtrW(hwnd_, GWL_EXSTYLE);
    constexpr LONG_PTR kBits = WS_EX_TRANSPARENT | WS_EX_NOACTIVATE;
    const LONG_PTR next = on ? style | kBits : style & ~kBits;
    if (next != style) ::SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, next);
}

void OverlayWindow::setTitle(const std::wstring& title) {
    if (title == title_) return;
    title_ = title;
    ::SetWindowTextW(hwnd_, title_.c_str());
    ::NotifyWinEvent(EVENT_OBJECT_NAMECHANGE, hwnd_, OBJID_WINDOW, CHILDID_SELF);
}

LRESULT CALLBACK OverlayWindow::proc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    auto* self = reinterpret_cast<OverlayWindow*>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return ::DefWindowProcW(hwnd, message, wParam, lParam);
    return self->handle(message, wParam, lParam);
}

LRESULT OverlayWindow::handle(UINT message, WPARAM wParam, LPARAM lParam) {
    const HWND hwnd = hwnd_;
    switch (message) {
    case WM_PAINT:
        ::ValidateRect(hwnd, nullptr);
        render();
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_DPICHANGED:
        return 0;  // границы окна задаёт владелец в физических пикселях
    case WM_NCDESTROY:
        ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        hwnd_ = nullptr;
        return ::DefWindowProcW(hwnd, message, wParam, lParam);
    default:
        break;
    }
    if (handler_) {
        // Исключение не должно пройти через код Windows.
        try {
            if (const auto result = handler_(message, wParam, lParam)) return *result;
        } catch (const winrt::hresult_error&) {
        } catch (const std::bad_alloc&) {
        }
    }
    if (message == WM_SIZE) invalidate();
    return ::DefWindowProcW(hwnd, message, wParam, lParam);
}

bool OverlayWindow::ensureSurface(SizeI size) {
    auto device = overlayDevice();
    if (!device) return false;
    if (device != device_) {
        releaseSurface();
        device_ = std::move(device);
    }
    if (!context_) {
        winrt::com_ptr<ID2D1DeviceContext> base;
        winrt::check_hresult(device_->d2d->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, base.put()));
        context_ = base.as<ID2D1DeviceContext5>();
        context_->SetDpi(96, 96);
        context_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);  // ClearType требует непрозрачного фона
    }
    if (swapChain_ && surfaceSize_ == size) return true;

    context_->SetTarget(nullptr);
    if (swapChain_) {
        winrt::check_hresult(swapChain_->ResizeBuffers(0, static_cast<UINT>(size.w), static_cast<UINT>(size.h),
                                                       DXGI_FORMAT_UNKNOWN, 0));
    } else {
        const auto dxgi = device_->d3d.as<IDXGIDevice>();
        winrt::com_ptr<IDXGIAdapter> adapter;
        winrt::check_hresult(dxgi->GetAdapter(adapter.put()));
        winrt::com_ptr<IDXGIFactory2> factory;
        winrt::check_hresult(adapter->GetParent(__uuidof(IDXGIFactory2), factory.put_void()));

        DXGI_SWAP_CHAIN_DESC1 desc{};
        desc.Width = static_cast<UINT>(size.w);
        desc.Height = static_cast<UINT>(size.h);
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 2;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        desc.Scaling = DXGI_SCALING_STRETCH;
        desc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
        winrt::check_hresult(
            factory->CreateSwapChainForComposition(device_->d3d.get(), &desc, nullptr, swapChain_.put()));

        winrt::check_hresult(::DCompositionCreateDevice(dxgi.get(), __uuidof(IDCompositionDevice),
                                                        composition_.put_void()));
        winrt::check_hresult(composition_->CreateTargetForHwnd(hwnd_, TRUE, target_.put()));
        winrt::check_hresult(composition_->CreateVisual(visual_.put()));
        winrt::check_hresult(visual_->SetContent(swapChain_.get()));
        winrt::check_hresult(target_->SetRoot(visual_.get()));
        winrt::check_hresult(composition_->Commit());
    }
    surfaceSize_ = size;
    return true;
}

void OverlayWindow::releaseSurface() {
    if (context_) context_->SetTarget(nullptr);
    context_ = nullptr;
    visual_ = nullptr;
    target_ = nullptr;
    composition_ = nullptr;
    swapChain_ = nullptr;
    surfaceSize_ = {};
}

void OverlayWindow::render() {
    RECT client{};
    ::GetClientRect(hwnd_, &client);
    const SizeI size{client.right, client.bottom};
    if (size.empty() || !painter_) return;
    HRESULT hr = S_OK;
    try {
        if (!ensureSurface(size)) return;
        winrt::com_ptr<IDXGISurface> surface;
        winrt::check_hresult(swapChain_->GetBuffer(0, __uuidof(IDXGISurface), surface.put_void()));
        const auto properties = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
        winrt::com_ptr<ID2D1Bitmap1> target;
        winrt::check_hresult(context_->CreateBitmapFromDxgiSurface(surface.get(), &properties, target.put()));
        context_->SetTarget(target.get());
        context_->BeginDraw();
        context_->Clear(D2D1::ColorF(0, 0, 0, 0));
        painter_(OverlayFrame{*context_, *device_, size});
        hr = context_->EndDraw();
        context_->SetTarget(nullptr);
        if (SUCCEEDED(hr)) hr = swapChain_->Present(0, 0);
    } catch (const winrt::hresult_error& error) {
        hr = error.code();
        if (context_) context_->SetTarget(nullptr);
    } catch (const std::bad_alloc&) {
        hr = E_OUTOFMEMORY;
    }
    if (SUCCEEDED(hr)) {
        failures_ = 0;
        return;
    }
    releaseSurface();
    device_.reset();
    if (++failures_ <= kRenderRetries) invalidate();
}

}  // namespace sk
