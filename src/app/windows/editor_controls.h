#pragma once
// Кнопки инструментов, меню цвета и толщины, подтверждение — общие для обоих редакторов.
#include <cstdint>
#include <functional>
#include <string>

#include "../../core/privacy/masks.h"
#include "../controls/ui_kit.h"

namespace sk {

struct SwatchColor {
    std::uint32_t argb;
    const wchar_t* name;
};
inline constexpr SwatchColor kSwatches[] = {
    {0xFFFFDF88, L"Жёлтый"}, {0xFFFF8974, L"Коралловый"}, {0xFFBF383C, L"Красный"},  {0xFF92E2C5, L"Мятный"},
    {0xFF157362, L"Бирюзовый"}, {0xFF3D8BFF, L"Синий"},   {0xFFFFFFFF, L"Белый"},    {0xFF18332F, L"Тёмный"},
};
std::wstring swatchName(std::uint32_t argb);

inline constexpr const wchar_t* kMaskWarning = L"Детали могут остаться различимыми";
const wchar_t* maskKindName(MaskKind kind);
Icon maskKindIcon(MaskKind kind);

// Значок без подписи: название идёт в подсказку и доступное имя.
winrt::Microsoft::UI::Xaml::Controls::Button editorButton(Icon icon, std::wstring_view title, std::wstring_view id,
                                                          std::wstring_view keys, std::function<void()> run);
winrt::Microsoft::UI::Xaml::Controls::Primitives::ToggleButton editorToggle(Icon icon, std::wstring_view title,
                                                                           std::wstring_view id,
                                                                           std::function<void()> run);
winrt::Microsoft::UI::Xaml::Controls::Border editorDivider();

// Кнопку под фокусом сейчас выключат или спрячут (stays — нет): фокус заранее уходит на холст, иначе WinUI отдаст
// его соседней и повторный Enter нажмёт уже её. Programmatic: рамка видна, только если работали клавиатурой.
void yieldFocus(winrt::Microsoft::UI::Xaml::Controls::Control const& from, bool stays,
                winrt::Microsoft::UI::Xaml::Controls::Control const& canvas);

// Подтверждение поверх окна без вложенного цикла сообщений: «Стоп» остаётся доступен.
// nullptr — в окне уже открыт другой диалог.
winrt::Microsoft::UI::Xaml::Controls::ContentDialog confirmDialog(
    winrt::Microsoft::UI::Xaml::FrameworkElement const& root, std::wstring_view title, std::wstring_view text,
    std::wstring_view primary, std::function<void(bool)> done);

}  // namespace sk
