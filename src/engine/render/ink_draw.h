#pragma once
// Общие мелочи отрисовки Direct2D для разметки и указателя.
#include <string>

#include "../capture/graphics_device.h"

namespace sk {

inline D2D1_COLOR_F colorOf(std::uint32_t argb, float opacity = 1.0f) {
    const auto channel = [argb](int shift) { return static_cast<float>((argb >> shift) & 0xFF) / 255.0f; };
    return D2D1::ColorF(channel(16), channel(8), channel(0), channel(24) * opacity);
}

inline std::uint32_t withOpacity(std::uint32_t argb, float opacity) {
    const float alpha = static_cast<float>(argb >> 24) * (opacity < 0 ? 0.0f : opacity > 1 ? 1.0f : opacity);
    return (argb & 0x00FFFFFFu) | (static_cast<std::uint32_t>(alpha + 0.5f) << 24);
}

inline D2D1_POINT_2F pointOf(PointF p) { return D2D1::Point2F(p.x, p.y); }

// Подпись Segoe UI Semibold без переноса по ширине: переносы задаёт сам пользователь. Бросает hresult_error.
inline winrt::com_ptr<IDWriteTextLayout> textLayout(IDWriteFactory5& factory, const std::wstring& text,
                                                    float fontSize) {
    constexpr float kUnlimited = 65536.0f;
    winrt::com_ptr<IDWriteTextFormat> format;
    winrt::check_hresult(factory.CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                                                  DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                                  fontSize > 1.0f ? fontSize : 1.0f, L"ru-ru", format.put()));
    winrt::check_hresult(format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP));
    winrt::com_ptr<IDWriteTextLayout> layout;
    winrt::check_hresult(factory.CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), format.get(),
                                                  kUnlimited, kUnlimited, layout.put()));
    return layout;
}

}  // namespace sk
