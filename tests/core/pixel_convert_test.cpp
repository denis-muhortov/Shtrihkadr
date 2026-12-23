#include "../check.h"

#include <cstdlib>
#include <vector>

#include "../../src/core/video/pixel_convert.h"

using namespace sk;

namespace {
struct Nv12 { std::vector<std::uint8_t> y, uv; };

std::vector<std::uint8_t> solid(SizeI size, int r, int g, int b) {
    std::vector<std::uint8_t> v(static_cast<std::size_t>(size.w) * static_cast<std::size_t>(size.h) * 4);
    for (std::size_t i = 0; i < v.size(); i += 4) {
        v[i] = static_cast<std::uint8_t>(b);
        v[i + 1] = static_cast<std::uint8_t>(g);
        v[i + 2] = static_cast<std::uint8_t>(r);
        v[i + 3] = 255;
    }
    return v;
}
Nv12 convert(const std::vector<std::uint8_t>& bgra, SizeI size) {
    Nv12 out;
    out.y.assign(static_cast<std::size_t>(size.w) * static_cast<std::size_t>(size.h), 0);
    out.uv.assign(out.y.size() / 2, 0);
    bgraToNv12(bgra.data(), size.w * 4, size, out.y.data(), size.w, out.uv.data(), size.w);
    return out;
}
void expectColor(int r, int g, int b, int y, int u, int v) {
    const SizeI size{4, 4};
    const Nv12 n = convert(solid(size, r, g, b), size);
    for (const auto value : n.y) CHECK_EQ(int(value), y);
    for (std::size_t i = 0; i < n.uv.size(); i += 2) {
        CHECK_EQ(int(n.uv[i]), u);
        CHECK_EQ(int(n.uv[i + 1]), v);
    }
}
}  // namespace

TEST(pixel_nv12_bt709_limited_values) {
    expectColor(255, 255, 255, 235, 128, 128);
    expectColor(0, 0, 0, 16, 128, 128);
    expectColor(255, 0, 0, 63, 102, 240);
    expectColor(0, 255, 0, 173, 42, 26);
    expectColor(0, 0, 255, 32, 240, 118);
}

TEST(pixel_chroma_is_average_of_four) {
    const SizeI size{2, 2};
    auto image = solid(size, 0, 0, 0);
    image[2] = 255;       // (0,0) красный
    image[4 + 2] = 255;   // (1,0) красный
    const Nv12 n = convert(image, size);
    CHECK_EQ(int(n.y[0]), 63);
    CHECK_EQ(int(n.y[2]), 16);
    CHECK_EQ(int(n.uv[0]), 115);  // 128 - 25.7 / 2
    CHECK_EQ(int(n.uv[1]), 184);  // 128 + 112 / 2
}

TEST(pixel_strides_padding_is_untouched) {
    const SizeI size{6, 4};
    const int bgraStride = 6 * 4 + 8, yStride = 9, uvStride = 11;
    std::vector<std::uint8_t> bgra(static_cast<std::size_t>(bgraStride) * 4, 255);
    std::vector<std::uint8_t> y(static_cast<std::size_t>(yStride) * 4, 7), uv(static_cast<std::size_t>(uvStride) * 2, 7);
    bgraToNv12(bgra.data(), bgraStride, size, y.data(), yStride, uv.data(), uvStride);
    for (int row = 0; row < 4; ++row)
        for (int x = 0; x < yStride; ++x)
            CHECK_EQ(int(y[static_cast<std::size_t>(row * yStride + x)]), x < 6 ? 235 : 7);
    for (int row = 0; row < 2; ++row)
        for (int x = 0; x < uvStride; ++x)
            CHECK_EQ(int(uv[static_cast<std::size_t>(row * uvStride + x)]), x < 6 ? 128 : 7);
}

TEST(pixel_round_trip_is_close) {
    const SizeI size{2, 2};
    for (int r = 0; r <= 255; r += 51) {
        for (int g = 0; g <= 255; g += 51) {
            for (int b = 0; b <= 255; b += 51) {
                const Nv12 n = convert(solid(size, r, g, b), size);
                std::vector<std::uint8_t> back(16, 0);
                nv12ToBgra(n.y.data(), 2, n.uv.data(), 2, size, back.data(), 8);
                CHECK(std::abs(int(back[0]) - b) <= 3);
                CHECK(std::abs(int(back[1]) - g) <= 3);
                CHECK(std::abs(int(back[2]) - r) <= 3);
                CHECK_EQ(int(back[3]), 255);
            }
        }
    }
}

TEST(pixel_h264_parameter_sets_and_idr) {
    const std::vector<std::uint8_t> stream{
        0, 0, 0, 1, 0x09, 0xF0,              // разделитель
        0, 0, 0, 1, 0x67, 0x42, 0x00, 0x1F,  // SPS
        0, 0, 1, 0x68, 0xCE, 0x3C, 0x80,     // PPS, короткий старт-код
        0, 0, 1, 0x65, 0x88, 0x84};          // IDR
    const H264Info info = inspectH264(stream.data(), stream.size());
    CHECK(info.keyFrame);
    const std::vector<std::uint8_t> expected{0, 0, 0, 1, 0x67, 0x42, 0x00, 0x1F,
                                             0, 0, 0, 1, 0x68, 0xCE, 0x3C, 0x80};
    CHECK(info.parameterSets == expected);
}

TEST(pixel_h264_non_key_and_broken_input) {
    const std::vector<std::uint8_t> p{0, 0, 0, 1, 0x41, 0x9A, 0x00};
    const H264Info info = inspectH264(p.data(), p.size());
    CHECK(!info.keyFrame);
    CHECK(info.parameterSets.empty());
    for (const auto& data : {std::vector<std::uint8_t>{}, std::vector<std::uint8_t>{0, 0, 1},
                             std::vector<std::uint8_t>{0, 0}, std::vector<std::uint8_t>{0x65, 0x65, 0x65},
                             std::vector<std::uint8_t>{0, 0, 0, 0, 0, 1}}) {
        const H264Info broken = inspectH264(data.data(), data.size());
        CHECK(!broken.keyFrame);
        CHECK(broken.parameterSets.empty());
    }
    CHECK(!inspectH264(nullptr, 0).keyFrame);
}
