// Уменьшение картинки в памяти усреднением по площади: обложки и миниатюры истории.
#include <algorithm>
#include <cstdint>

#include "compositor.h"

namespace sk {

Image downscale(const Image& source, SizeI maxSize) {
    if (source.empty() || maxSize.empty() ||
        source.bgra.size() < static_cast<std::size_t>(source.stride()) * static_cast<std::size_t>(source.size.h)) {
        return {};
    }
    const SizeI from = source.size;
    if (from.w <= maxSize.w && from.h <= maxSize.h) return source;
    const SizeI to = fitInside(from, maxSize).size();
    Image result(to);
    // Ячейки делят исходник без пропусков и наложений.
    const auto edge = [](int index, int source_, int target) {
        return static_cast<int>(static_cast<std::int64_t>(index) * source_ / target);
    };
    for (int y = 0; y < to.h; ++y) {
        const int top = edge(y, from.h, to.h), bottom = std::max(top + 1, edge(y + 1, from.h, to.h));
        std::uint8_t* out = result.row(y);
        for (int x = 0; x < to.w; ++x) {
            const int left = edge(x, from.w, to.w), right = std::max(left + 1, edge(x + 1, from.w, to.w));
            std::uint64_t sum[4] = {};
            for (int row = top; row < bottom; ++row) {
                const std::uint8_t* pixel = source.row(row) + static_cast<std::size_t>(left) * 4;
                for (int column = left; column < right; ++column, pixel += 4) {
                    for (int c = 0; c < 4; ++c) sum[c] += pixel[c];
                }
            }
            const std::uint64_t count =
                static_cast<std::uint64_t>(right - left) * static_cast<std::uint64_t>(bottom - top);
            for (int c = 0; c < 4; ++c) out[x * 4 + c] = static_cast<std::uint8_t>((sum[c] + count / 2) / count);
        }
    }
    return result;
}

}  // namespace sk
