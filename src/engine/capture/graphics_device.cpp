// Одно устройство Direct3D 11 с Direct2D поверх него. Аппаратный адаптер, при отказе WARP.
#include "graphics_device.h"

#include <iterator>
#include <new>

#include "capture_interop.h"

namespace sk {
namespace {

HRESULT createDevice(D3D_DRIVER_TYPE driver, UINT flags, winrt::com_ptr<ID3D11Device>& out) {
    static constexpr D3D_FEATURE_LEVEL kLevels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0,
                                                    D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};
    out = nullptr;
    return ::D3D11CreateDevice(nullptr, driver, nullptr, flags, kLevels, static_cast<UINT>(std::size(kLevels)),
                               D3D11_SDK_VERSION, out.put(), nullptr, nullptr);
}

// На машине без видеокарты «аппаратным» оказывается Basic Render Driver: это тоже программный путь.
bool softwareAdapter(IDXGIDevice& device) {
    winrt::com_ptr<IDXGIAdapter> adapter;
    if (FAILED(device.GetAdapter(adapter.put()))) return false;
    const auto adapter1 = adapter.try_as<IDXGIAdapter1>();
    DXGI_ADAPTER_DESC1 desc{};
    if (!adapter1 || FAILED(adapter1->GetDesc1(&desc))) return false;
    return (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0;
}

}  // namespace

Result<std::shared_ptr<GraphicsDevice>> GraphicsDevice::create(bool forceSoftware) {
    try {
        auto device = std::make_shared<GraphicsDevice>();
        winrt::com_ptr<ID3D11Device> base;
        HRESULT hr = E_FAIL;
        constexpr UINT kFlags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
        if (!forceSoftware) {
            // Поддержка видео нужна аппаратным кодировщикам; без неё устройство всё равно годится.
            hr = createDevice(D3D_DRIVER_TYPE_HARDWARE, kFlags | D3D11_CREATE_DEVICE_VIDEO_SUPPORT, base);
            if (FAILED(hr)) hr = createDevice(D3D_DRIVER_TYPE_HARDWARE, kFlags, base);
        }
        if (FAILED(hr)) {
            hr = createDevice(D3D_DRIVER_TYPE_WARP, kFlags, base);
            device->software = true;
        }
        if (FAILED(hr)) return hrError(ErrorCode::GraphicsDeviceLost, hr);

        winrt::com_ptr<ID3D11DeviceContext> immediate;
        base->GetImmediateContext(immediate.put());
        device->context = immediate.as<ID3D11DeviceContext4>();
        device->d3d = base.as<ID3D11Device5>();
        // ID3D11Multithread отдаёт immediate context, а не устройство.
        immediate.as<ID3D11Multithread>()->SetMultithreadProtected(TRUE);

        const auto dxgi = base.as<IDXGIDevice>();
        if (softwareAdapter(*dxgi)) device->software = true;

        const D2D1_FACTORY_OPTIONS options{};
        winrt::check_hresult(::D2D1CreateFactory(D2D1_FACTORY_TYPE_MULTI_THREADED, __uuidof(ID2D1Factory6), &options,
                                                 device->d2dFactory.put_void()));
        winrt::check_hresult(device->d2dFactory->CreateDevice(dxgi.get(), device->d2d.put()));
        winrt::check_hresult(::DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory5),
                                                   reinterpret_cast<::IUnknown**>(device->dwrite.put())));

        winrt::com_ptr<::IInspectable> inspectable;
        winrt::check_hresult(::CreateDirect3D11DeviceFromDXGIDevice(dxgi.get(), inspectable.put()));
        device->winrtDevice = inspectable.as<winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice>();
        return device;
    } catch (const winrt::hresult_error& error) {
        return hrError(ErrorCode::GraphicsDeviceLost, error.code());
    } catch (const std::bad_alloc&) {
        return hrError(ErrorCode::GraphicsDeviceLost, E_OUTOFMEMORY);
    }
}

bool GraphicsDevice::lost() const { return !d3d || FAILED(d3d->GetDeviceRemovedReason()); }

}  // namespace sk
