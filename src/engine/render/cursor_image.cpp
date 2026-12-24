#include "cursor_image.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <vector>

#include "cursor_scheme.h"

namespace sk {
namespace {

constexpr int kMaxCursorSide = 1024;  // самый крупный указатель на экране с масштабом 300 % — 768

std::atomic<std::uint64_t> nextKey{0};

struct BitmapTraits {
    using Handle = HBITMAP;
    static Handle invalid() { return nullptr; }
    static void close(Handle h) { ::DeleteObject(h); }
};
struct DcTraits {
    using Handle = HDC;
    static Handle invalid() { return nullptr; }
    static void close(Handle h) { ::DeleteDC(h); }
};

// Строки сверху вниз, 32 бита на точку; однобитная маска превращается в чёрное и белое.
std::vector<std::uint8_t> pixelsOf(HDC dc, HBITMAP bitmap, int width, int height) {
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    std::vector<std::uint8_t> data(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
    if (::GetDIBits(dc, bitmap, 0, static_cast<UINT>(height), data.data(), &info, DIB_RGB_COLORS) != height) {
        data.clear();
    }
    return data;
}

bool anyColor(const std::uint8_t* pixel) { return pixel[0] != 0 || pixel[1] != 0 || pixel[2] != 0; }

std::shared_ptr<const CursorImage> readCursor(HCURSOR cursor) {
    if (!cursor) return nullptr;
    ICONINFOEXW info{};
    info.cbSize = sizeof(info);
    if (!::GetIconInfoExW(cursor, &info)) return nullptr;
    const Unique<BitmapTraits> mask(info.hbmMask), color(info.hbmColor);
    BITMAP layout{};
    if (!mask || ::GetObjectW(color ? color.get() : mask.get(), sizeof(layout), &layout) == 0) return nullptr;
    // У одноцветного курсора маска двойной высоты: сверху AND, снизу XOR.
    const int width = layout.bmWidth;
    const int height = color ? layout.bmHeight : layout.bmHeight / 2;
    if (width <= 0 || height <= 0 || width > kMaxCursorSide || height > kMaxCursorSide) return nullptr;

    const Unique<DcTraits> dc(::CreateCompatibleDC(nullptr));
    if (!dc) return nullptr;
    const auto masks = pixelsOf(dc.get(), mask.get(), width, color ? height : height * 2);
    std::vector<std::uint8_t> colors;
    if (color) colors = pixelsOf(dc.get(), color.get(), width, height);
    if (masks.empty() || (color && colors.empty())) return nullptr;

    auto image = std::make_shared<CursorImage>();
    image->size = {width, height};
    image->hotspot = {static_cast<int>(info.xHotspot), static_cast<int>(info.yHotspot)};
    const std::size_t pixels = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    image->bgra.assign(pixels * 4, 0);

    bool alpha = false;
    for (std::size_t i = 3; i < colors.size() && !alpha; i += 4) alpha = colors[i] != 0;

    const auto invert = [&](std::size_t i) {
        if (image->inverted.empty()) image->inverted.assign(pixels, 0);
        image->inverted[i] = 1;
    };
    for (std::size_t i = 0; i < pixels; ++i) {
        std::uint8_t* out = image->bgra.data() + i * 4;
        if (alpha) {
            const std::uint8_t* in = colors.data() + i * 4;
            for (int c = 0; c < 3; ++c) out[c] = static_cast<std::uint8_t>((in[c] * in[3] + 127) / 255);
            out[3] = in[3];
            continue;
        }
        const bool keep = anyColor(masks.data() + i * 4);  // AND = 1: фон остаётся
        const std::uint8_t* in = color ? colors.data() + i * 4 : masks.data() + (pixels + i) * 4;
        if (!keep) {
            for (int c = 0; c < 3; ++c) out[c] = in[c];
            out[3] = 0xFF;
        } else if (anyColor(in)) {
            invert(i);
        }
    }
    image->key = ++nextKey;
    return image;
}

}  // namespace

std::shared_ptr<const CursorImage> resizedCursor(const CursorImage& image, SizeI size) {
    auto result = std::make_shared<CursorImage>();
    result->size = size;
    const double sx = static_cast<double>(size.w) / image.size.w, sy = static_cast<double>(size.h) / image.size.h;
    result->hotspot = {static_cast<int>(std::lround(image.hotspot.x * sx)),
                       static_cast<int>(std::lround(image.hotspot.y * sy))};
    const auto pixels = static_cast<std::size_t>(size.w) * static_cast<std::size_t>(size.h);
    result->bgra.resize(pixels * 4);
    if (!image.inverted.empty()) result->inverted.resize(pixels);
    const auto index = [](const SizeI& of, int x, int y) {
        return static_cast<std::size_t>(y) * static_cast<std::size_t>(of.w) + static_cast<std::size_t>(x);
    };
    // Точка за краем картинки прозрачна, поэтому кромка у самого края тоже сглаживается.
    const auto at = [&](int x, int y, std::size_t channel) -> double {
        if (x < 0 || y < 0 || x >= image.size.w || y >= image.size.h) return 0;
        return image.bgra[index(image.size, x, y) * 4 + channel];
    };
    for (int y = 0; y < size.h; ++y) {
        const double v = (y + 0.5) / sy - 0.5;
        const int top = static_cast<int>(std::floor(v));
        for (int x = 0; x < size.w; ++x) {
            const double u = (x + 0.5) / sx - 0.5;
            const int left = static_cast<int>(std::floor(u));
            const std::size_t to = index(size, x, y);
            for (std::size_t c = 0; c < 4; ++c) {
                const double upper = std::lerp(at(left, top, c), at(left + 1, top, c), u - left);
                const double lower = std::lerp(at(left, top + 1, c), at(left + 1, top + 1, c), u - left);
                result->bgra[to * 4 + c] = static_cast<std::uint8_t>(std::lround(std::lerp(upper, lower, v - top)));
            }
            if (result->inverted.empty()) continue;
            result->inverted[to] = image.inverted[index(image.size, std::min(static_cast<int>(x / sx), image.size.w - 1),
                                                        std::min(static_cast<int>(y / sy), image.size.h - 1))];
        }
    }
    result->key = ++nextKey;
    return result;
}

std::shared_ptr<const CursorImage> loadCursorImage(HCURSOR cursor, int systemWidth) {
    const auto plain = readCursor(cursor);
    if (!plain || systemWidth <= 0 || systemWidth == plain->size.w || !isSystemCursor(cursor)) return plain;
    const int width = std::min(systemWidth, kMaxCursorSide);
    const SizeI wanted{width, std::clamp(static_cast<int>(std::lround(static_cast<double>(plain->size.h) * width /
                                                                      plain->size.w)), 1, kMaxCursorSide)};
    const UniqueCursor copy = reloadCursor(cursor, wanted);
    const auto image = copy ? readCursor(copy.get()) : nullptr;
    const CursorImage& best = image ? *image : *plain;
    if (image && image->size == wanted) return image;
    return resizedCursor(best, wanted);
}

}  // namespace sk
