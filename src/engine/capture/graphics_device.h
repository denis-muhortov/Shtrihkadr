#pragma once
// win.h первым: NOMINMAX должен действовать до заголовков Direct3D, которые тянут windows.h.
#include "../platform/win.h"

#include <d2d1_3.h>
#include <d3d11_4.h>
#include <dwrite_3.h>
#include <dxgi1_6.h>

#include <memory>

#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>

namespace sk {

// Direct3D 11 + Direct2D на одном устройстве. Аппаратный адаптер, при отказе WARP.
// Устройство помечено как многопоточное: захват, композитор и снимки работают из разных потоков.
struct GraphicsDevice {
    winrt::com_ptr<ID3D11Device5> d3d;
    winrt::com_ptr<ID3D11DeviceContext4> context;
    winrt::com_ptr<ID2D1Factory6> d2dFactory;
    winrt::com_ptr<ID2D1Device5> d2d;
    winrt::com_ptr<IDWriteFactory5> dwrite;
    winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice winrtDevice{nullptr};
    bool software = false;

    static Result<std::shared_ptr<GraphicsDevice>> create(bool forceSoftware = false);
    bool lost() const;  // GetDeviceRemovedReason
};

}  // namespace sk
