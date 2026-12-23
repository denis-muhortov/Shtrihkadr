#pragma once
#include <memory>
#include <string>
#include <vector>

#include "../../core/ink/ink_model.h"
#include "../../core/privacy/masks.h"
#include "../../core/settings/settings.h"

namespace sk {

struct ClickRing {
    PointF at;            // координаты источника
    bool right = false;   // правый клик — двойное кольцо
    float progress = 0;   // 0..1 за 350 мс
};

struct CursorImage {
    std::uint64_t key = 0;    // меняется вместе с формой указателя
    SizeI size;
    PointI hotspot;
    std::vector<std::uint8_t> bgra;      // предумноженная альфа
    std::vector<std::uint8_t> inverted;  // 1 байт на пиксель: инвертирующая часть (текстовый курсор); может быть пустым
};

// Состояние указателя относительно источника на момент кадра.
struct PointerState {
    bool inside = false;      // указатель над источником и не занят служебным окном
    PointF at;
    std::shared_ptr<const CursorImage> image;
    std::vector<ClickRing> rings;
    std::wstring hint;        // «Ctrl+C» или пусто
    float hintOpacity = 0;
};

struct PointerStyle {
    bool cursor = true;
    bool halo = false;
    float haloRadius = 28;    // физические пиксели
    std::uint32_t haloColor = 0xFFFFDF88;
    float haloOpacity = 0.45f;
    bool clicks = false;
    bool hints = false;
    bool reducedMotion = false;
    float scale = 1;          // DPI источника / 96
};

// Всё, что добавляется к кадру. Порядок наложения закреплён в композиторе: указатель и эффекты,
// рисунки, затем маски последними.
struct Scene {
    PointerState pointer;
    PointerStyle pointerStyle;
    std::shared_ptr<const std::vector<InkShape>> ink;
    std::shared_ptr<const MaskSet> masks;
};

}  // namespace sk
