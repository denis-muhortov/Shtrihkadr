#pragma once
#include <string>

#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "../controls/ui_kit.h"
#include "../../engine/capture/capture_target.h"

namespace sk::picker {

// Строка списка источников: номер, миниатюра, две подписи и галочка выбранного.
struct SourceRow {
    CaptureTarget target;
    std::wstring name;     // доступное имя без пометки выбора
    std::wstring search;   // по чему ищет поле поиска
    winrt::Microsoft::UI::Xaml::Controls::Button button{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Image picture{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Border badge{nullptr};
    winrt::Shtrihkadr::SkIcon placeholder{nullptr};
    winrt::Shtrihkadr::SkIcon check{nullptr};
    bool thumbnail = true;  // свёрнутое окно снять нечем
};

struct RowSpec {
    CaptureTarget target;
    std::wstring badge;    // номер экрана; пусто — без плашки
    Icon icon = Icon::Window;
    std::wstring title;
    std::wstring details;
    std::wstring id;       // AutomationId
    std::wstring search;
    bool enabled = true;
    bool thumbnail = true;
};

SourceRow makeRow(const RowSpec& spec, winrt::Microsoft::UI::Xaml::FrameworkElement const& theme);
void markRow(const SourceRow& row, bool selected, winrt::Microsoft::UI::Xaml::FrameworkElement const& theme);

}  // namespace sk::picker
