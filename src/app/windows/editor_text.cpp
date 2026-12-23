#include "pch.h"
#include "editor_text.h"

#include <cmath>

#include "../../engine/render/ink_draw.h"

namespace sk {

SizeI measureLabel(const std::wstring& text, float fontSize) {
    try {
        static winrt::com_ptr<IDWriteFactory5> factory;  // только поток интерфейса
        if (!factory) {
            winrt::check_hresult(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory5),
                                                     reinterpret_cast<::IUnknown**>(factory.put())));
        }
        const auto layout = textLayout(*factory, text, fontSize);
        DWRITE_TEXT_METRICS metrics{};
        winrt::check_hresult(layout->GetMetrics(&metrics));
        return {static_cast<int>(std::ceil(metrics.widthIncludingTrailingWhitespace)),
                static_cast<int>(std::ceil(metrics.height))};
    } catch (const winrt::hresult_error&) {
        // Приблизительный размер: подпись остаётся выделяемой.
        return {static_cast<int>(fontSize * 0.6f * static_cast<float>(text.size())),
                static_cast<int>(fontSize * 1.4f)};
    }
}

}  // namespace sk
