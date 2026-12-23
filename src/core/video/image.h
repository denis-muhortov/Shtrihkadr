#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

#include "../geometry/geometry.h"

namespace sk {

// Картинка в оперативной памяти: BGRA, 8 бит, строки без выравнивания.
struct Image {
    SizeI size;
    std::vector<std::uint8_t> bgra;

    Image() = default;
    explicit Image(SizeI s) : size(s), bgra(static_cast<std::size_t>(s.w) * static_cast<std::size_t>(s.h) * 4) {}

    bool empty() const { return size.empty() || bgra.empty(); }
    int stride() const { return size.w * 4; }
    std::uint8_t* row(int y) { return bgra.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(stride()); }
    const std::uint8_t* row(int y) const {
        return bgra.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(stride());
    }
};

}  // namespace sk
