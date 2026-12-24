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

// Указатель самой Windows. Размер из параметров действует только на такие: свои указатели программ Windows
// показывает как есть.
bool isSystemCursor(HCURSOR cursor);

// Системный указатель, загруженный заново: из файла схемы сразу нужного размера, а без файла — рисунок из ресурсов
// Windows, размер которого может отличаться от size. Пусто, если загрузить нельзя.
UniqueCursor reloadCursor(HCURSOR cursor, SizeI size);

}  // namespace sk
