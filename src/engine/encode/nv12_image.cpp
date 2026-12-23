#include "nv12_image.h"

#include "../../core/video/pixel_convert.h"

namespace sk {
namespace {

struct Layout {
    UINT32 width = 0;   // размер буфера декодера, кратный блоку
    UINT32 height = 0;
    SizeI visible;
    int left = 0;
    int top = 0;
    int stride = 0;
};

HRESULT readLayout(IMFMediaType* type, Layout& l) {
    const HRESULT hr = ::MFGetAttributeSize(type, MF_MT_FRAME_SIZE, &l.width, &l.height);
    if (FAILED(hr)) return hr;
    l.visible = SizeI{static_cast<int>(l.width), static_cast<int>(l.height)};
    MFVideoArea area{};
    if (SUCCEEDED(type->GetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE, reinterpret_cast<UINT8*>(&area), sizeof(area),
                                nullptr))) {
        l.left = area.OffsetX.value & ~1;
        l.top = area.OffsetY.value & ~1;
        l.visible = SizeI{static_cast<int>(area.Area.cx), static_cast<int>(area.Area.cy)};
    }
    l.stride = static_cast<INT32>(::MFGetAttributeUINT32(type, MF_MT_DEFAULT_STRIDE, l.width));
    const bool sane = l.visible.w > 0 && l.visible.h > 0 && l.left >= 0 && l.top >= 0 &&
                      static_cast<UINT32>(l.left + l.visible.w) <= l.width &&
                      static_cast<UINT32>(l.top + l.visible.h) <= l.height && l.width <= 32'768 &&
                      l.height <= 32'768 && l.stride >= static_cast<int>(l.width);
    return sane ? S_OK : MF_E_INVALIDMEDIATYPE;
}

void convert(const std::uint8_t* data, int stride, const Layout& l, Image& out) {
    const std::size_t pitch = static_cast<std::size_t>(stride);
    const std::uint8_t* y = data + pitch * static_cast<std::size_t>(l.top) + l.left;
    const std::uint8_t* uv = data + pitch * l.height + pitch * static_cast<std::size_t>(l.top / 2) + l.left;
    // Преобразование требует чётных сторон; нечётный край отрезается.
    const SizeI size{l.visible.w & ~1, l.visible.h & ~1};
    out = Image(size);
    nv12ToBgra(y, stride, uv, stride, size, out.bgra.data(), out.stride());
}

}  // namespace

HRESULT nv12SampleToImage(IMFSample* sample, IMFMediaType* type, Image& out) {
    Layout layout;
    HRESULT hr = readLayout(type, layout);
    if (FAILED(hr)) return hr;

    DWORD count = 0;
    hr = sample->GetBufferCount(&count);
    if (FAILED(hr)) return hr;
    winrt::com_ptr<IMFMediaBuffer> buffer;
    hr = count == 1 ? sample->GetBufferByIndex(0, buffer.put()) : sample->ConvertToContiguousBuffer(buffer.put());
    if (FAILED(hr)) return hr;

    // Двумерный буфер знает свой настоящий шаг строки.
    if (auto surface = buffer.try_as<IMF2DBuffer>()) {
        BYTE* data = nullptr;
        LONG pitch = 0;
        if (SUCCEEDED(surface->Lock2D(&data, &pitch))) {
            hr = pitch >= static_cast<LONG>(layout.width) ? S_OK : MF_E_INVALIDMEDIATYPE;
            if (SUCCEEDED(hr)) convert(data, static_cast<int>(pitch), layout, out);
            surface->Unlock2D();
            return hr;
        }
    }
    BufferLock lock(buffer.get());
    if (FAILED(lock.result())) return lock.result();
    const std::size_t need = static_cast<std::size_t>(layout.stride) * layout.height * 3 / 2;
    if (lock.length() < need) return MF_E_BUFFERTOOSMALL;
    convert(lock.data(), layout.stride, layout, out);
    return S_OK;
}

}  // namespace sk
