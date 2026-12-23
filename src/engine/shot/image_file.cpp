#include "image_file.h"

#include <objidl.h>
#include <wincodec.h>

#include <cstring>
#include <new>
#include <vector>

#include "../platform/clipboard_access.h"
#include "../platform/file_io.h"
#include "../platform/shell.h"

namespace sk {
namespace {

// Защита от повреждённого файла с огромными размерами в заголовке.
constexpr std::uint64_t kMaxPixels = 128u * 1024u * 1024u;

bool sizeFits(std::uint64_t width, std::uint64_t height) {
    return width > 0 && height > 0 && width <= 65'535 && height <= 65'535 && width * height <= kMaxPixels;
}

bool validImage(const Image& image) {
    if (image.size.w <= 0 || image.size.h <= 0) return false;
    const auto width = static_cast<std::uint64_t>(image.size.w);
    const auto height = static_cast<std::uint64_t>(image.size.h);
    return sizeFits(width, height) && image.bgra.size() >= width * height * 4;
}

HRESULT createFactory(winrt::com_ptr<IWICImagingFactory>& factory) {
    return ::CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(factory.put()));
}

HRESULT encodeInto(const Image& image, IStream* stream) {
    winrt::com_ptr<IWICImagingFactory> factory;
    HRESULT hr = createFactory(factory);
    if (FAILED(hr)) return hr;
    winrt::com_ptr<IWICBitmapEncoder> encoder;
    hr = factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.put());
    if (FAILED(hr)) return hr;
    hr = encoder->Initialize(stream, WICBitmapEncoderNoCache);
    if (FAILED(hr)) return hr;
    winrt::com_ptr<IWICBitmapFrameEncode> frame;
    hr = encoder->CreateNewFrame(frame.put(), nullptr);
    if (FAILED(hr)) return hr;
    hr = frame->Initialize(nullptr);
    if (FAILED(hr)) return hr;
    const auto width = static_cast<UINT>(image.size.w);
    const auto height = static_cast<UINT>(image.size.h);
    hr = frame->SetSize(width, height);
    if (FAILED(hr)) return hr;
    WICPixelFormatGUID format = GUID_WICPixelFormat24bppBGR;
    hr = frame->SetPixelFormat(&format);
    if (FAILED(hr)) return hr;
    if (!::IsEqualGUID(format, GUID_WICPixelFormat24bppBGR)) return WINCODEC_ERR_UNSUPPORTEDPIXELFORMAT;

    // Альфу захвата не сохраняем: прозрачные участки окна иначе «пропали» бы при просмотре.
    const UINT stride = width * 3;
    std::vector<BYTE> row(stride);
    for (int y = 0; y < image.size.h; ++y) {
        const std::uint8_t* source = image.row(y);
        for (UINT x = 0; x < width; ++x) std::memcpy(&row[x * 3], source + x * 4, 3);
        hr = frame->WritePixels(1, stride, stride, row.data());
        if (FAILED(hr)) return hr;
    }
    hr = frame->Commit();
    if (FAILED(hr)) return hr;
    return encoder->Commit();
}

Result<std::vector<BYTE>> encodePng(const Image& image) {
    using Out = Result<std::vector<BYTE>>;
    const auto failed = [](HRESULT hr) { return Out(hrError(ErrorCode::FileFailed, hr)); };
    winrt::com_ptr<IStream> stream;
    HRESULT hr = ::CreateStreamOnHGlobal(nullptr, TRUE, stream.put());
    if (FAILED(hr)) return failed(hr);
    hr = encodeInto(image, stream.get());
    if (FAILED(hr)) return failed(hr);
    STATSTG stat{};
    hr = stream->Stat(&stat, STATFLAG_NONAME);
    if (FAILED(hr)) return failed(hr);
    HGLOBAL memory = nullptr;
    hr = ::GetHGlobalFromStream(stream.get(), &memory);
    if (FAILED(hr)) return failed(hr);
    const void* data = ::GlobalLock(memory);
    if (data == nullptr) return Out(lastError(ErrorCode::FileFailed));
    struct Unlock {
        HGLOBAL memory;
        ~Unlock() { ::GlobalUnlock(memory); }
    } unlock{memory};
    const auto* bytes = static_cast<const BYTE*>(data);
    return Out(std::vector<BYTE>(bytes, bytes + static_cast<std::size_t>(stat.cbSize.QuadPart)));
}

Result<Image> decode(const std::filesystem::path& path) {
    using Out = Result<Image>;
    winrt::com_ptr<IWICImagingFactory> factory;
    HRESULT hr = createFactory(factory);
    if (FAILED(hr)) return Out(hrError(ErrorCode::FileFailed, hr));
    winrt::com_ptr<IWICBitmapDecoder> decoder;
    hr = factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand,
                                            decoder.put());
    if (FAILED(hr)) {
        const bool damaged = hr == WINCODEC_ERR_COMPONENTNOTFOUND || hr == WINCODEC_ERR_BADHEADER ||
                             hr == WINCODEC_ERR_BADIMAGE || hr == WINCODEC_ERR_UNKNOWNIMAGEFORMAT;
        return Out(hrError(damaged ? ErrorCode::Corrupted : ErrorCode::FileFailed, hr));
    }
    const auto corrupted = [](HRESULT code) { return Out(hrError(ErrorCode::Corrupted, code)); };
    winrt::com_ptr<IWICBitmapFrameDecode> frame;
    hr = decoder->GetFrame(0, frame.put());
    if (FAILED(hr)) return corrupted(hr);
    UINT width = 0, height = 0;
    hr = frame->GetSize(&width, &height);
    if (FAILED(hr)) return corrupted(hr);
    if (!sizeFits(width, height)) return corrupted(E_INVALIDARG);
    winrt::com_ptr<IWICFormatConverter> converter;
    hr = factory->CreateFormatConverter(converter.put());
    if (FAILED(hr)) return corrupted(hr);
    hr = converter->Initialize(frame.get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0.0,
                               WICBitmapPaletteTypeCustom);
    if (FAILED(hr)) return corrupted(hr);
    Image image(SizeI{static_cast<int>(width), static_cast<int>(height)});
    hr = converter->CopyPixels(nullptr, width * 4, static_cast<UINT>(image.bgra.size()), image.bgra.data());
    if (FAILED(hr)) return corrupted(hr);
    return Out(std::move(image));
}

// Высота положительная, строки снизу вверх: перевёрнутые DIB понимают не все программы.
std::vector<BYTE> makeDib(const Image& image) {
    const auto stride = static_cast<std::size_t>(image.size.w) * 4;
    const std::size_t pixels = stride * static_cast<std::size_t>(image.size.h);
    BITMAPV5HEADER header{};
    header.bV5Size = sizeof(header);
    header.bV5Width = image.size.w;
    header.bV5Height = image.size.h;
    header.bV5Planes = 1;
    header.bV5BitCount = 32;
    header.bV5Compression = BI_RGB;
    header.bV5SizeImage = static_cast<DWORD>(pixels);
    header.bV5CSType = LCS_sRGB;
    header.bV5Intent = LCS_GM_IMAGES;

    std::vector<BYTE> block(sizeof(header) + pixels);
    std::memcpy(block.data(), &header, sizeof(header));
    BYTE* target = block.data() + sizeof(header);
    for (int y = image.size.h - 1; y >= 0; --y, target += stride) {
        std::memcpy(target, image.row(y), stride);
        for (std::size_t x = 3; x < stride; x += 4) target[x] = 0xFF;
    }
    return block;
}

}  // namespace

Error savePng(const Image& image, const std::filesystem::path& path) {
    if (!validImage(image) || path.empty()) return Error{ErrorCode::InvalidArgument, 0};
    try {
        const ComScope com;
        const Result<std::vector<BYTE>> png = encodePng(image);
        if (!png) return png.error();
        const std::filesystem::path temp = tempSibling(path);
        if (const Error error = writeNewFile(temp, png->data(), png.value().size())) return error;
        const Error error = moveFileNoReplace(temp, path);
        if (error) ::DeleteFileW(temp.c_str());
        return error;
    } catch (const std::bad_alloc&) {
        return hrError(ErrorCode::FileFailed, E_OUTOFMEMORY);
    } catch (...) {
        return Error{ErrorCode::FileFailed, static_cast<std::int32_t>(winrt::to_hresult().value)};
    }
}

Result<Image> loadImage(const std::filesystem::path& path) {
    try {
        const ComScope com;
        return decode(path);
    } catch (const std::bad_alloc&) {
        return Result<Image>(hrError(ErrorCode::FileFailed, E_OUTOFMEMORY));
    } catch (...) {
        return Result<Image>(ErrorCode::FileFailed, static_cast<std::int32_t>(winrt::to_hresult().value));
    }
}

Error copyImageToClipboard(HWND owner, const Image& image) {
    if (!validImage(image)) return Error{ErrorCode::InvalidArgument, 0};
    try {
        const ComScope com;
        // Всё готовим заранее, чтобы держать буфер обмена открытым как можно меньше.
        const std::vector<BYTE> dib = makeDib(image);
        const Result<std::vector<BYTE>> png = encodePng(image);
        if (!png) return png.error();
        ClipboardSession clipboard(owner);
        if (const Error error = clipboard.set(CF_DIBV5, dib.data(), dib.size())) return error;
        return clipboard.set(::RegisterClipboardFormatW(L"PNG"), png->data(), png.value().size());
    } catch (const std::bad_alloc&) {
        return hrError(ErrorCode::FileFailed, E_OUTOFMEMORY);
    } catch (...) {
        return Error{ErrorCode::FileFailed, static_cast<std::int32_t>(winrt::to_hresult().value)};
    }
}

}  // namespace sk
