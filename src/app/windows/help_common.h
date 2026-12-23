#pragma once
#include <functional>
#include <string>

#include "../controls/ui_kit.h"

// Общее для настроек, истории и справки: версия, файлы бренда, подтверждение.
namespace sk::help {

namespace mux = winrt::Microsoft::UI::Xaml;

std::wstring versionText();

// Вариант файла из assets\brand под текущую тему; mono — для контрастной.
std::wstring_view themedBrand(std::wstring_view light, std::wstring_view dark, std::wstring_view mono);
// Одноцветные варианты (mono, wordmark) перекрашиваются в цвет текста темы элемента themed.
void showBrand(mux::Controls::Image const& image, std::wstring_view file, mux::FrameworkElement const& themed);

// Диалог в обычном окне. Отмена выбрана по умолчанию; yes выполняется только после подтверждения.
void confirm(mux::FrameworkElement const& root, std::wstring_view title, std::wstring_view text,
             std::wstring_view action, std::function<void()> yes);

}  // namespace sk::help
