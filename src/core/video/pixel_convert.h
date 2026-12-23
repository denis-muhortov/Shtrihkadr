#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

#include "../geometry/geometry.h"

namespace sk {

// BGRA (SDR, sRGB) → NV12 BT.709 с ограниченным диапазоном. Стороны чётные.
// y — плоскость яркости, uv — чередующиеся U и V половинного разрешения.
void bgraToNv12(const std::uint8_t* bgra, int bgraStride, SizeI size,
                std::uint8_t* y, int yStride, std::uint8_t* uv, int uvStride);

// Обратное преобразование для тестов и обложек.
void nv12ToBgra(const std::uint8_t* y, int yStride, const std::uint8_t* uv, int uvStride,
                SizeI size, std::uint8_t* bgra, int bgraStride);

// Разбор потока H.264 Annex B: есть ли в сэмпле опорный кадр (NAL 5), и вырезка SPS/PPS.
struct H264Info {
    bool keyFrame = false;
    std::vector<std::uint8_t> parameterSets;  // SPS и PPS со стартовыми кодами
};
H264Info inspectH264(const std::uint8_t* data, std::size_t size);

}  // namespace sk
