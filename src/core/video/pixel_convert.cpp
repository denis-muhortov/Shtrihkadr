#include "pixel_convert.h"

#include <algorithm>
#include <cstddef>

namespace sk {
namespace {

// BT.709, ограниченный диапазон, коэффициенты в долях 1/65536. Суммы по строкам UV равны нулю,
// поэтому серый даёт ровно 128.
constexpr std::int32_t kYr = 11966, kYg = 40254, kYb = 4064;
constexpr std::int32_t kUr = -6596, kUg = -22188, kUb = 28784;
constexpr std::int32_t kVr = 28784, kVg = -26145, kVb = -2639;

// Строки без ветвлений и с целыми числами: компилятор векторизует их сам.
void lumaRow(const std::uint8_t* bgra, std::uint8_t* y, int width) {
    for (int x = 0; x < width; ++x) {
        const std::int32_t b = bgra[x * 4], g = bgra[x * 4 + 1], r = bgra[x * 4 + 2];
        y[x] = static_cast<std::uint8_t>((kYr * r + kYg * g + kYb * b + (16 << 16) + (1 << 15)) >> 16);
    }
}

void chromaRow(const std::uint8_t* top, const std::uint8_t* bottom, std::uint8_t* uv, int width) {
    constexpr std::int32_t bias = (128 << 18) + (1 << 17);
    for (int x = 0; x < width / 2; ++x) {
        const std::uint8_t* a = top + x * 8;
        const std::uint8_t* c = bottom + x * 8;
        const std::int32_t b = a[0] + a[4] + c[0] + c[4];
        const std::int32_t g = a[1] + a[5] + c[1] + c[5];
        const std::int32_t r = a[2] + a[6] + c[2] + c[6];
        uv[x * 2] = static_cast<std::uint8_t>((kUr * r + kUg * g + kUb * b + bias) >> 18);
        uv[x * 2 + 1] = static_cast<std::uint8_t>((kVr * r + kVg * g + kVb * b + bias) >> 18);
    }
}

std::uint8_t clampByte(std::int32_t fixed) {
    return static_cast<std::uint8_t>(std::clamp((fixed + (1 << 15)) >> 16, 0, 255));
}

// Положение ближайшего старт-кода 00 00 01 начиная с from; size, если его нет.
std::size_t findStartCode(const std::uint8_t* data, std::size_t size, std::size_t from) {
    for (std::size_t i = from; i + 3 <= size; ++i) {
        if (data[i] == 0 && data[i + 1] == 0 && data[i + 2] == 1) return i;
    }
    return size;
}

}  // namespace

void bgraToNv12(const std::uint8_t* bgra, int bgraStride, SizeI size,
                std::uint8_t* y, int yStride, std::uint8_t* uv, int uvStride) {
    for (int row = 0; row + 1 < size.h; row += 2) {
        const std::uint8_t* top = bgra + static_cast<std::ptrdiff_t>(row) * bgraStride;
        const std::uint8_t* bottom = top + bgraStride;
        std::uint8_t* yTop = y + static_cast<std::ptrdiff_t>(row) * yStride;
        lumaRow(top, yTop, size.w);
        lumaRow(bottom, yTop + yStride, size.w);
        chromaRow(top, bottom, uv + static_cast<std::ptrdiff_t>(row / 2) * uvStride, size.w);
    }
}

void nv12ToBgra(const std::uint8_t* y, int yStride, const std::uint8_t* uv, int uvStride,
                SizeI size, std::uint8_t* bgra, int bgraStride) {
    for (int row = 0; row < size.h; ++row) {
        const std::uint8_t* yRow = y + static_cast<std::ptrdiff_t>(row) * yStride;
        const std::uint8_t* uvRow = uv + static_cast<std::ptrdiff_t>(row / 2) * uvStride;
        std::uint8_t* out = bgra + static_cast<std::ptrdiff_t>(row) * bgraStride;
        for (int x = 0; x < size.w; ++x) {
            const std::int32_t luma = 76309 * (yRow[x] - 16);
            const std::int32_t u = uvRow[x / 2 * 2] - 128, v = uvRow[x / 2 * 2 + 1] - 128;
            out[x * 4] = clampByte(luma + 138438 * u);
            out[x * 4 + 1] = clampByte(luma - 13975 * u - 34925 * v);
            out[x * 4 + 2] = clampByte(luma + 117489 * v);
            out[x * 4 + 3] = 255;
        }
    }
}

H264Info inspectH264(const std::uint8_t* data, std::size_t size) {
    H264Info info;
    if (!data) return info;
    std::size_t code = findStartCode(data, size, 0);
    while (code < size) {
        const std::size_t begin = code + 3;
        const std::size_t next = findStartCode(data, size, begin);
        // Нули перед следующим кодом принадлежат ему (четырёхбайтовый вариант), а не этому блоку.
        std::size_t end = next;
        while (end > begin && data[end - 1] == 0) --end;
        if (end > begin) {
            const int type = data[begin] & 0x1F;
            if (type == 5) info.keyFrame = true;
            if (type == 7 || type == 8) {
                info.parameterSets.insert(info.parameterSets.end(), {0, 0, 0, 1});
                info.parameterSets.insert(info.parameterSets.end(), data + begin, data + end);
            }
        }
        code = next;
    }
    return info;
}

}  // namespace sk
