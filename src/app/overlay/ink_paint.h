#pragma once
// Что видно на холсте: пояснения, рамка выделения, набираемая подпись и подсказка.
#include <optional>
#include <string>
#include <vector>

#include "../../engine/render/ink_renderer.h"
#include "ink_text.h"
#include "overlay_draw.h"
#include "overlay_window.h"

namespace sk {

struct InkPicture {
    std::vector<InkShape> shapes;
    std::optional<RectF> selection;
    const InkTextEdit* edit = nullptr;
    float scale = 1;
    std::wstring hint;
    RectI hintArea;  // часть холста, видимая на мониторе
    OverlayColors colors{};
};

void paintInk(const OverlayFrame& frame, InkRenderer& renderer, const InkPicture& picture);

// Размер подписи так же, как его измеряет отрисовщик ролика.
SizeI measureInkText(const std::wstring& text, float fontSize);
// Место каретки и позиция в строке под точкой; координаты источника.
RectF inkCaret(const InkTextEdit& edit);
std::size_t inkCaretAt(const InkTextEdit& edit, PointF at);

}  // namespace sk
