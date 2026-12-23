#pragma once
// Связка C++/WinRT с классическими интерфейсами Direct3D и Windows.Graphics.Capture.
#include "graphics_device.h"

#include <inspectable.h>

#ifdef _MSC_VER
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#else
// Только для проверки типов вне MSVC: заголовки MinGW здесь не компилируются, объявления повторяют SDK.
struct IGraphicsCaptureItemInterop : ::IUnknown {
    virtual HRESULT __stdcall CreateForWindow(HWND window, REFIID iid, void** result) = 0;
    virtual HRESULT __stdcall CreateForMonitor(HMONITOR monitor, REFIID iid, void** result) = 0;
};
__CRT_UUID_DECL(IGraphicsCaptureItemInterop, 0x3628E81B, 0x3CAC, 0x4C60, 0xB7, 0xF4, 0x23, 0xCE, 0x0E, 0x0C, 0x33,
                0x56)
extern "C" HRESULT __stdcall CreateDirect3D11DeviceFromDXGIDevice(IDXGIDevice* dxgiDevice,
                                                                 ::IInspectable** graphicsDevice);
namespace Windows::Graphics::DirectX::Direct3D11 {
struct IDirect3DDxgiInterfaceAccess : ::IUnknown {
    virtual HRESULT __stdcall GetInterface(REFIID iid, void** object) = 0;
};
}  // namespace Windows::Graphics::DirectX::Direct3D11
__CRT_UUID_DECL(Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess, 0xA9B3D012, 0x3DF2, 0x4EE3,
                0xB8, 0xD1, 0x86, 0x95, 0xF4, 0x57, 0xD3, 0xC1)
#endif
