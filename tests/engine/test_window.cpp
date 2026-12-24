#include "test_window.h"

#include <d3d11.h>
#include <dcomp.h>
#include <dwmapi.h>
#include <dxgi1_2.h>

#include <algorithm>
#include <chrono>
#include <mutex>
#include <utility>

#include "../../src/engine/platform/window_list.h"

namespace {

constexpr const wchar_t* kClassName = L"ShtrihkadrTestWindow";
constexpr UINT_PTR kTimer = 1;
constexpr DWORD kExcludeFromCapture = 0x00000011;  // WDA_EXCLUDEFROMCAPTURE
constexpr DWORD kCornerAttribute = 33;             // DWMWA_WINDOW_CORNER_PREFERENCE
constexpr int kNoRounding = 1;                     // DWMWCP_DONOTROUND

COLORREF colorRef(std::uint32_t rgb) { return RGB((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF); }

void fill(HDC dc, const sk::RectI& rect, std::uint32_t rgb) {
    const HBRUSH brush = ::CreateSolidBrush(colorRef(rgb));
    if (!brush) return;
    const RECT area = sk::toRECT(rect);
    ::FillRect(dc, &area, brush);
    ::DeleteObject(brush);
}

sk::SizeI clientSize(HWND window) {
    RECT rect{};
    if (!::GetClientRect(window, &rect)) return {};
    return {rect.right, rect.bottom};
}

int stripeHeight(int height) { return std::max(8, height / 10); }

sk::RectI cellIn(sk::SizeI size, int column, int row) {
    const int grid = size.h - stripeHeight(size.h);
    return sk::RectI::fromEdges(column * size.w / TestWindow::kColumns, row * grid / TestWindow::kRows,
                                (column + 1) * size.w / TestWindow::kColumns, (row + 1) * grid / TestWindow::kRows);
}

}  // namespace

struct TestWindow::Composition {
    winrt::com_ptr<ID3D11Device> d3d;
    winrt::com_ptr<IDXGISwapChain1> chain;
    winrt::com_ptr<IDCompositionDevice> device;
    winrt::com_ptr<IDCompositionTarget> target;
    winrt::com_ptr<IDCompositionVisual> visual;
};

TestWindow::TestWindow(int x, int y, int w, int h) : TestWindow(x, y, w, h, Surface::Grid, 0) {}

TestWindow::TestWindow(int x, int y, int w, int h, Surface surface, std::uint32_t rgb)
    : surface_(surface), rgb_(rgb) {
    std::promise<HWND> created;
    auto window = created.get_future();
    thread_ = std::thread([this, place = sk::RectI{x, y, w, h}, promise = std::move(created)]() mutable {
        run(place, std::move(promise));
    });
    if (window.wait_for(std::chrono::seconds(5)) == std::future_status::ready) hwnd_ = window.get();
    settle();
}

TestWindow::~TestWindow() { close(); }

void TestWindow::run(sk::RectI place, std::promise<HWND> created) {
    threadId_ = ::GetCurrentThreadId();
    const HINSTANCE instance = ::GetModuleHandleW(nullptr);
    static std::once_flag registered;
    std::call_once(registered, [instance] {
        WNDCLASSEXW info{};
        info.cbSize = sizeof(info);
        info.style = CS_HREDRAW | CS_VREDRAW;
        info.lpfnWndProc = &TestWindow::proc;
        info.hInstance = instance;
        info.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
        info.lpszClassName = kClassName;
        ::RegisterClassExW(&info);
    });
    DWORD extended = WS_EX_TOPMOST | WS_EX_APPWINDOW;
    if (surface_ == Surface::Layered) extended |= WS_EX_LAYERED;
    if (surface_ == Surface::Composition) extended |= WS_EX_NOREDIRECTIONBITMAP;
    const HWND window = ::CreateWindowExW(extended, kClassName, L"sk test window",
                                          WS_POPUP | WS_SYSMENU | WS_MINIMIZEBOX, place.x, place.y, place.w, place.h,
                                          nullptr, nullptr, instance, this);
    if (window) {
        // Анимации и скругление углов сделали бы пиксели кадра зависящими от момента съёмки.
        const BOOL off = TRUE;
        ::DwmSetWindowAttribute(window, DWMWA_TRANSITIONS_FORCEDISABLED, &off, sizeof(off));
        ::DwmSetWindowAttribute(window, kCornerAttribute, &kNoRounding, sizeof(kNoRounding));
        if (surface_ == Surface::Layered) painted_ = ::SetLayeredWindowAttributes(window, 0, 255, LWA_ALPHA) != FALSE;
        if (surface_ == Surface::Composition) painted_ = compose(window, place.size());
        // Не ShowWindow: первый его вызов в процессе может взять «скрытый» режим от запустившей программы.
        ::SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0,
                       SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        ::UpdateWindow(window);
        if (surface_ == Surface::Grid) ::SetTimer(window, kTimer, 30, nullptr);
    }
    created.set_value(window);
    if (!window) return;
    MSG message{};
    while (::GetMessageW(&message, nullptr, 0, 0) > 0) {
        ::TranslateMessage(&message);
        ::DispatchMessageW(&message);
    }
    composition_.reset();
}

bool TestWindow::compose(HWND window, sk::SizeI size) {
    try {
        auto parts = std::make_unique<Composition>();
        winrt::com_ptr<ID3D11DeviceContext> context;
        HRESULT hr = ::D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                         nullptr, 0, D3D11_SDK_VERSION, parts->d3d.put(), nullptr, context.put());
        if (FAILED(hr)) {
            hr = ::D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                     nullptr, 0, D3D11_SDK_VERSION, parts->d3d.put(), nullptr, context.put());
        }
        winrt::check_hresult(hr);
        const auto dxgi = parts->d3d.as<IDXGIDevice>();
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
        desc.Scaling = DXGI_SCALING_STRETCH;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        desc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
        winrt::check_hresult(
            factory->CreateSwapChainForComposition(parts->d3d.get(), &desc, nullptr, parts->chain.put()));

        winrt::com_ptr<ID3D11Texture2D> buffer;
        winrt::check_hresult(parts->chain->GetBuffer(0, __uuidof(ID3D11Texture2D), buffer.put_void()));
        winrt::com_ptr<ID3D11RenderTargetView> view;
        winrt::check_hresult(parts->d3d->CreateRenderTargetView(buffer.get(), nullptr, view.put()));
        const float color[4] = {static_cast<float>((rgb_ >> 16) & 0xFF) / 255.0f,
                                static_cast<float>((rgb_ >> 8) & 0xFF) / 255.0f,
                                static_cast<float>(rgb_ & 0xFF) / 255.0f, 1.0f};
        context->ClearRenderTargetView(view.get(), color);
        winrt::check_hresult(parts->chain->Present(0, 0));

        winrt::check_hresult(
            ::DCompositionCreateDevice(dxgi.get(), __uuidof(IDCompositionDevice), parts->device.put_void()));
        winrt::check_hresult(parts->device->CreateTargetForHwnd(window, TRUE, parts->target.put()));
        winrt::check_hresult(parts->device->CreateVisual(parts->visual.put()));
        winrt::check_hresult(parts->visual->SetContent(parts->chain.get()));
        winrt::check_hresult(parts->target->SetRoot(parts->visual.get()));
        winrt::check_hresult(parts->device->Commit());
        composition_ = std::move(parts);
        return true;
    } catch (const winrt::hresult_error&) {
        return false;
    }
}

void TestWindow::paint(HWND window, HDC dc) const {
    const sk::SizeI size = clientSize(window);
    if (surface_ != Surface::Grid) {
        fill(dc, {0, 0, size.w, size.h}, rgb_);
        return;
    }
    for (int row = 0; row < kRows; ++row) {
        for (int column = 0; column < kColumns; ++column) {
            fill(dc, cellIn(size, column, row), cellColor(column, row));
        }
    }
    const int top = size.h - stripeHeight(size.h);
    const int block = std::max(8, size.w / 8);
    fill(dc, {0, top, size.w, size.h - top}, 0x202020);
    fill(dc, {offset_ % std::max(1, size.w), top, block, size.h - top}, 0xE0E0E0);
}

LRESULT TestWindow::handle(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            PAINTSTRUCT info{};
            const HDC dc = ::BeginPaint(window, &info);
            if (dc && surface_ != Surface::Composition) paint(window, dc);
            ::EndPaint(window, &info);
            return 0;
        }
        case WM_TIMER: {
            offset_ += 7;
            const sk::SizeI size = clientSize(window);
            const RECT stripe{0, size.h - stripeHeight(size.h), size.w, size.h};
            ::InvalidateRect(window, &stripe, FALSE);
            return 0;
        }
        case WM_DESTROY:
            ::KillTimer(window, kTimer);
            composition_.reset();
            ::PostQuitMessage(0);
            return 0;
        default: return ::DefWindowProcW(window, message, wParam, lParam);
    }
}

LRESULT CALLBACK TestWindow::proc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        ::SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
    }
    auto* self = reinterpret_cast<TestWindow*>(::GetWindowLongPtrW(window, GWLP_USERDATA));
    return self ? self->handle(window, message, wParam, lParam) : ::DefWindowProcW(window, message, wParam, lParam);
}

void TestWindow::resize(int w, int h) {
    ::SetWindowPos(hwnd_, nullptr, 0, 0, w, h, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    settle();
}

void TestWindow::move(int x, int y) {
    ::SetWindowPos(hwnd_, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    settle();
}

void TestWindow::minimize() {
    ::ShowWindow(hwnd_, SW_SHOWMINNOACTIVE);
    settle();
}

void TestWindow::restore() {
    ::ShowWindow(hwnd_, SW_RESTORE);
    ::SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    settle();
}

void TestWindow::close() {
    if (!thread_.joinable()) return;
    if (hwnd_) {
        DWORD_PTR result = 0;
        // Окно уничтожает только его поток; если он не отвечает, просим завершить цикл.
        if (!::SendMessageTimeoutW(hwnd_, WM_CLOSE, 0, 0, SMTO_ABORTIFHUNG, 2000, &result)) {
            ::PostThreadMessageW(threadId_, WM_QUIT, 0, 0);
        }
    }
    thread_.join();
    hwnd_ = nullptr;
}

void TestWindow::recolor(std::uint32_t rgb) {
    rgb_ = rgb;
    ::RedrawWindow(hwnd_, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
}

bool TestWindow::excludeFromCapture() {
    if (!::SetWindowDisplayAffinity(hwnd_, kExcludeFromCapture)) return false;
    DWORD current = 0;
    return ::GetWindowDisplayAffinity(hwnd_, &current) && current == kExcludeFromCapture;
}

void TestWindow::settle() const {
    ::DwmFlush();
    ::Sleep(200);
    ::DwmFlush();
}

sk::RectI TestWindow::bounds() const { return sk::windowFrame(hwnd_); }

std::uint32_t TestWindow::cellColor(int column, int row) {
    static constexpr std::uint32_t kColors[kRows][kColumns] = {
        {0xC00000, 0x00C000, 0x0000C0, 0xC0C000},
        {0x00C0C0, 0xC000C0, 0xFF8000, 0x8040FF},
        {0xFFFFFF, 0x808080, 0x40C080, 0xC08040},
    };
    return kColors[row][column];
}

sk::RectI TestWindow::cellRect(int column, int row) const { return cellIn(clientSize(hwnd_), column, row); }

sk::PointI TestWindow::cellCenter(int column, int row) const {
    const sk::RectI cell = cellRect(column, row);
    return {cell.x + cell.w / 2, cell.y + cell.h / 2};
}
