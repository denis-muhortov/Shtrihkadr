#include "gpu_surface.h"

#include <cstring>

#include "../capture/gpu_lock.h"
#include "../platform/clock.h"
#include "../platform/precise_wait.h"

namespace sk {
namespace {

constexpr Ticks kReadTimeout = 2 * kTicksPerSecond;
// Копия обычно готова за доли миллисекунды. Дольше ждать активно нельзя: без видеокарты ту же работу делает процессор.
constexpr Ticks kSpinTime = kTicksPerMs;
constexpr Ticks kReadPause = kTicksPerMs / 2;

D3D11_TEXTURE2D_DESC describe(SizeI size) {
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = static_cast<UINT>(size.w);
    desc.Height = static_cast<UINT>(size.h);
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    return desc;
}

}  // namespace

void Surface::ensure(const GraphicsDevice& device, ID2D1DeviceContext& context, SizeI wanted) {
    if (bitmap && size == wanted) return;
    reset();
    D3D11_TEXTURE2D_DESC desc = describe(wanted);
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    winrt::com_ptr<ID3D11Texture2D> created;
    winrt::check_hresult(device.d3d->CreateTexture2D(&desc, nullptr, created.put()));

    D2D1_BITMAP_PROPERTIES1 properties{};
    properties.pixelFormat = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE);
    properties.dpiX = 96;
    properties.dpiY = 96;
    properties.bitmapOptions = D2D1_BITMAP_OPTIONS_TARGET;
    const auto surface = created.as<IDXGISurface>();
    winrt::com_ptr<ID2D1Bitmap1> target;
    winrt::check_hresult(context.CreateBitmapFromDxgiSurface(surface.get(), &properties, target.put()));
    texture = created;
    bitmap = target;
    size = wanted;
}

void Readback::copy(const GraphicsDevice& device, ID3D11Texture2D& source, SizeI size) {
    if (!staging_ || size_ != size) {
        reset();
        D3D11_TEXTURE2D_DESC desc = describe(size);
        desc.Usage = D3D11_USAGE_STAGING;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        winrt::check_hresult(device.d3d->CreateTexture2D(&desc, nullptr, staging_.put()));
        size_ = size;
    }
    device.context->CopySubresourceRegion(staging_.get(), 0, 0, 0, 0, &source, 0, nullptr);
    device.context->Flush();
}

Error Readback::fetch(const GraphicsDevice& device, Image& output) {
    if (!staging_) return {ErrorCode::CaptureFailed};
    // Память готовится до отображения: исключение не должно оставить текстуру отображённой.
    const std::size_t bytes = static_cast<std::size_t>(size_.w) * static_cast<std::size_t>(size_.h) * 4;
    if (output.size != size_ || output.bgra.size() != bytes) output = Image(size_);

    const Ticks started = now();
    D3D11_MAPPED_SUBRESOURCE mapped{};
    for (;;) {
        HRESULT hr = S_OK;
        {
            const GpuLock lock(device);
            hr = device.context->Map(staging_.get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped);
        }
        if (SUCCEEDED(hr)) break;
        if (hr != DXGI_ERROR_WAS_STILL_DRAWING) {
            return hrError(device.lost() ? ErrorCode::GraphicsDeviceLost : ErrorCode::CaptureFailed, hr);
        }
        const Ticks waited = now() - started;
        if (waited > kReadTimeout) return hrError(ErrorCode::CaptureFailed, HRESULT_FROM_WIN32(ERROR_TIMEOUT));
        if (waited < kSpinTime) ::SwitchToThread();
        else preciseSleep(kReadPause);
    }
    // Отображённую staging-текстуру никто больше не трогает: копирование идёт без замка.
    const auto* data = static_cast<const std::uint8_t*>(mapped.pData);
    const std::size_t row = static_cast<std::size_t>(size_.w) * 4;
    for (int y = 0; y < size_.h; ++y) {
        std::uint8_t* to = output.row(y);
        std::memcpy(to, data + static_cast<std::size_t>(y) * mapped.RowPitch, row);
        for (std::size_t x = 3; x < row; x += 4) to[x] = 0xFF;
    }
    const GpuLock lock(device);
    device.context->Unmap(staging_.get(), 0);
    return {};
}

}  // namespace sk
