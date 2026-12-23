// Миниатюры для списка источников средствами GDI: без сеанса WGC и без его рамки на экране.
#include "frame_source.h"

#include <cstring>
#include <new>

#include "../platform/journal.h"

namespace sk {
namespace {

#ifndef PW_RENDERFULLCONTENT
constexpr UINT PW_RENDERFULLCONTENT = 0x00000002;
#endif

struct MemoryDcTraits {
    using Handle = HDC;
    static Handle invalid() { return nullptr; }
    static void close(Handle h) { ::DeleteDC(h); }
};
struct BitmapTraits {
    using Handle = HBITMAP;
    static Handle invalid() { return nullptr; }
    static void close(Handle h) { ::DeleteObject(h); }
};

class ScreenDc {
public:
    ScreenDc() : dc_(::GetDC(nullptr)) {}
    ~ScreenDc() {
        if (dc_) ::ReleaseDC(nullptr, dc_);
    }
    ScreenDc(const ScreenDc&) = delete;
    ScreenDc& operator=(const ScreenDc&) = delete;
    HDC get() const { return dc_; }

private:
    HDC dc_;
};

// Контекст в памяти с 32-битной картинкой, строки сверху вниз.
class Canvas {
public:
    Canvas() = default;
    ~Canvas() {
        if (previous_) ::SelectObject(dc_.get(), previous_);
    }
    Canvas(const Canvas&) = delete;
    Canvas& operator=(const Canvas&) = delete;

    bool create(HDC reference, SizeI size) {
        dc_.reset(::CreateCompatibleDC(reference));
        if (!dc_) return false;
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(info.bmiHeader);
        info.bmiHeader.biWidth = size.w;
        info.bmiHeader.biHeight = -size.h;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        void* memory = nullptr;
        bitmap_.reset(::CreateDIBSection(reference, &info, DIB_RGB_COLORS, &memory, nullptr, 0));
        if (!bitmap_) return false;
        bits_ = static_cast<const std::uint8_t*>(memory);
        previous_ = ::SelectObject(dc_.get(), bitmap_.get());
        return previous_ != nullptr;
    }
    HDC dc() const { return dc_.get(); }
    const std::uint8_t* bits() const { return bits_; }

private:
    Unique<BitmapTraits> bitmap_;  // объявлен раньше контекста: удаляется после него
    Unique<MemoryDcTraits> dc_;
    HGDIOBJ previous_ = nullptr;
    const std::uint8_t* bits_ = nullptr;
};

Result<Image> shrink(HDC source, const RectI& from, SizeI maxSize, DWORD operation) {
    const SizeI size = fitInside(from.size(), maxSize).size();
    if (size.empty()) return Error{ErrorCode::InvalidArgument};
    Canvas canvas;
    if (!canvas.create(source, size)) return lastError(ErrorCode::CaptureFailed);
    ::SetStretchBltMode(canvas.dc(), HALFTONE);
    ::SetBrushOrgEx(canvas.dc(), 0, 0, nullptr);  // требуется после включения HALFTONE
    if (!::StretchBlt(canvas.dc(), 0, 0, size.w, size.h, source, from.x, from.y, from.w, from.h, operation)) {
        return lastError(ErrorCode::CaptureFailed);
    }
    ::GdiFlush();
    Image image(size);
    std::memcpy(image.bgra.data(), canvas.bits(), image.bgra.size());
    for (std::size_t i = 3; i < image.bgra.size(); i += 4) image.bgra[i] = 0xFF;  // GDI альфу не заполняет
    return image;
}

Result<Image> windowThumbnail(HWND window, const RectI& frame, SizeI maxSize) {
    // PrintWindow ждёт ответа окна: зависшая программа остановила бы весь список.
    if (::IsHungAppWindow(window)) return Error{ErrorCode::CaptureFailed};
    RECT rect{};
    if (!::GetWindowRect(window, &rect)) return lastError(ErrorCode::SourceUnavailable);
    const RectI outer = toRect(rect);
    if (outer.empty()) return Error{ErrorCode::SourceUnavailable};
    const ScreenDc screen;
    if (!screen.get()) return Error{ErrorCode::CaptureFailed};
    Canvas full;
    if (!full.create(screen.get(), outer.size())) return lastError(ErrorCode::CaptureFailed);
    if (!::PrintWindow(window, full.dc(), PW_RENDERFULLCONTENT)) return lastError(ErrorCode::CaptureFailed);
    ::GdiFlush();
    // Картинка начинается с угла GetWindowRect: невидимые рамки изменения размера отрезаются.
    RectI visible = intersect(frame.offset(-outer.x, -outer.y), {0, 0, outer.w, outer.h});
    if (visible.empty()) visible = {0, 0, outer.w, outer.h};
    return shrink(full.dc(), visible, maxSize, SRCCOPY);
}

}  // namespace

Result<Image> captureThumbnail(const CaptureTarget& target, SizeI maxSize) {
    try {
        if (target.kind == TargetKind::None || maxSize.empty()) return Error{ErrorCode::InvalidArgument};
        const TargetState state = inspectTarget(target);
        if (state.status == TargetStatus::Gone) return Error{ErrorCode::SourceUnavailable};
        if (state.status == TargetStatus::Minimized) return Error{ErrorCode::SourceMinimized};
        if (target.kind == TargetKind::Window) return windowThumbnail(target.window, state.desktop, maxSize);
        const ScreenDc screen;
        if (!screen.get()) return Error{ErrorCode::CaptureFailed};
        return shrink(screen.get(), state.desktop, maxSize, SRCCOPY | CAPTUREBLT);
    } catch (const std::bad_alloc&) {
        return hrError(ErrorCode::CaptureFailed, E_OUTOFMEMORY);
    } catch (const std::exception&) {
        journal("capture.thumbnail_failed");
        return Error{ErrorCode::CaptureFailed};
    }
}

}  // namespace sk
