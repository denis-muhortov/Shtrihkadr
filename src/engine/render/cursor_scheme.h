#pragma once
#include <cstdint>

#include "../platform/win.h"

namespace sk {

struct CursorTraits {
    using Handle = HCURSOR;
    static Handle invalid() { return nullptr; }
    static void close(Handle h) { ::DestroyCursor(h); }
};
using UniqueCursor = Unique<CursorTraits>;

// Размер указателя из параметров Windows («Специальные возможности» → «Указатель мыши»). revision меняется вместе
// с размером, цветом и схемой: картинки, снятые раньше, больше не годятся.
struct CursorSettings {
    int base = 32;  // сторона обычной картинки 32 × 32 на экране с масштабом 100 %
    std::uint64_t revision = 0;
    bool operator==(const CursorSettings&) const = default;
};
CursorSettings cursorSettings();

// Копия указателя другого размера. Системный берётся из файла схемы, где есть крупные рисунки, остальные
// растягиваются, как это делает сама Windows. Пусто, если сделать копию нельзя.
UniqueCursor cursorOfSize(HCURSOR cursor, SizeI size);

}  // namespace sk
