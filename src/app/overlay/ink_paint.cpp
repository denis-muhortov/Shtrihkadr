#include "ink_paint.h"

#include <algorithm>
#include <cmath>

#include "../../engine/render/ink_draw.h"

namespace sk {
namespace {

winrt::com_ptr<IDWriteTextLayout> layoutFor(const std::wstring& text, float fontSize) {
    const auto device = overlayDevice();
    if (!device) return nullptr;
    return textLayout(*device->dwrite, text, fontSize);
}

// Рамка набора и каретка: светлая и тёмная линии читаются на любом фоне.
void paintEdit(ID2D1RenderTarget& target, const InkTextEdit& edit, float scale) {
    const SizeI size = measureInkText(edit.text, edit.style.fontSize);
    const RectF caret = inkCaret(edit);
    const float pad = 4 * scale;
    const float width = std::max(static_cast<float>(size.w), edit.style.fontSize * 3);
    const float height = std::max(static_cast<float>(size.h), caret.h);
    const D2D1_RECT_F box = D2D1::RectF(edit.at.x - pad, edit.at.y - pad, edit.at.x + width + pad,
                                        edit.at.y + height + pad);
    const D2D1_COLOR_F light = D2D1::ColorF(0xFFFFFF), dark = D2D1::ColorF(0x14211F);
    strokeRounded(target, box, 4 * scale, light, 3 * scale);
    strokeRounded(target, box, 4 * scale, dark, scale);
    const D2D1_RECT_F bar = D2D1::RectF(caret.x, caret.y, caret.x + 2 * scale, caret.y + caret.h);
    strokeRounded(target, bar, 0, light, 2 * scale);
    fillRounded(target, bar, 0, dark);
}

}  // namespace

SizeI measureInkText(const std::wstring& text, float fontSize) {
    if (text.empty()) return {};
    try {
        if (const auto layout = layoutFor(text, fontSize)) {
            DWRITE_TEXT_METRICS metrics{};
            winrt::check_hresult(layout->GetMetrics(&metrics));
            return {static_cast<int>(std::ceil(metrics.widthIncludingTrailingWhitespace)),
                    static_cast<int>(std::ceil(metrics.height))};
        }
    } catch (const winrt::hresult_error&) {
    }
    return {};
}

RectF inkCaret(const InkTextEdit& edit) {
    RectF caret{edit.at.x, edit.at.y, 2, edit.style.fontSize * 1.33f};
    try {
        if (const auto layout = layoutFor(edit.text, edit.style.fontSize)) {
            float x = 0, y = 0;
            DWRITE_HIT_TEST_METRICS metrics{};
            winrt::check_hresult(
                layout->HitTestTextPosition(static_cast<UINT32>(edit.caret), FALSE, &x, &y, &metrics));
            caret = {edit.at.x + x, edit.at.y + y, 2, metrics.height};
        }
    } catch (const winrt::hresult_error&) {
    }
    return caret;
}

std::size_t inkCaretAt(const InkTextEdit& edit, PointF at) {
    try {
        if (const auto layout = layoutFor(edit.text, edit.style.fontSize)) {
            BOOL trailing = FALSE, inside = FALSE;
            DWRITE_HIT_TEST_METRICS metrics{};
            winrt::check_hresult(
                layout->HitTestPoint(at.x - edit.at.x, at.y - edit.at.y, &trailing, &inside, &metrics));
            const std::size_t position = metrics.textPosition + (trailing ? metrics.length : 0u);
            return std::min(position, edit.text.size());
        }
    } catch (const winrt::hresult_error&) {
    }
    return edit.text.size();
}

void paintInk(const OverlayFrame& frame, InkRenderer& renderer, const InkPicture& picture) {
    renderer.draw(picture.shapes);
    if (picture.selection) renderer.drawSelection(*picture.selection, picture.scale);
    if (picture.edit) paintEdit(frame.context, *picture.edit, picture.scale);
    if (picture.hint.empty()) return;
    const float cx = static_cast<float>(picture.hintArea.x) + static_cast<float>(picture.hintArea.w) / 2;
    const float top = static_cast<float>(picture.hintArea.y) + 16 * picture.scale;
    drawPill(frame.context, *frame.device.dwrite, picture.hint, cx, top, picture.scale, picture.colors, frame.size);
}

}  // namespace sk
