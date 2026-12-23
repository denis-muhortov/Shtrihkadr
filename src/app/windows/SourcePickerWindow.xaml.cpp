#include "pch.h"
#include "SourcePickerWindow.xaml.h"
#if __has_include("SourcePickerWindow.g.cpp")
#include "SourcePickerWindow.g.cpp"
#endif

#include <string>

#include "../controls/ui_kit.h"
#include "../model/app_controller.h"

namespace winrt::Shtrihkadr::implementation {
namespace {

using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;
using sk::picker::Mode;
using sk::picker::Tab;

void display(UIElement const& element, bool visible) {
    element.Visibility(visible ? Visibility::Visible : Visibility::Collapsed);
}

void describe(Control const& control, std::wstring_view id, std::wstring_view title) {
    Automation::AutomationProperties::SetAutomationId(control, hstring{id});
    sk::ui::describeElement(control, title);
}

void line(TextBlock const& block, std::wstring const& value) {
    block.Text(hstring{value});
    display(block, !value.empty());
}

}  // namespace

void SourcePickerWindow::setup() {
    describe(ScreenTab(), L"SourceTabScreen", L"Экран");
    describe(WindowTab(), L"SourceTabWindow", L"Окно");
    describe(RegionTab(), L"SourceTabRegion", L"Область");
    describe(CloseButton(), L"SourceClose", L"Закрыть");
    describe(SearchBox(), L"SourceSearch", L"Поиск окна");
    describe(RefreshButton(), L"SourceRefresh", L"Обновить список окон");
    describe(IdentifyButton(), L"SourceIdentify", L"Показать номера экранов");
    describe(PickRegionButton(), L"SourcePickRegion", L"Выделить область");
    describe(LastRegionButton(), L"SourceLastRegion", L"Последняя область");
    describe(MaskButton(), L"SourceMasks", L"Скрыть участок");
    describe(DoneButton(), L"SourceDone", L"Готово");
}

void SourcePickerWindow::arrange(Mode mode, Tab tab) {
    const bool tabs = mode == Mode::Tabs;
    display(Header(), !tabs);
    HeaderTitle().Text(mode == Mode::Window ? L"Снимок окна" : L"Снимок экрана");
    display(Tabs(), tabs);
    display(Footer(), tabs);

    ScreenTab().IsChecked(tab == Tab::Screen);
    WindowTab().IsChecked(tab == Tab::Window);
    RegionTab().IsChecked(tab == Tab::Region);

    display(SearchRow(), tab == Tab::Window);
    display(WindowHint(), tabs && tab == Tab::Window);
    display(Scroller(), tab != Tab::Region);
    display(IdentifyButton(), tab == Tab::Screen);
    display(RegionPanel(), tab == Tab::Region);
    display(EmptyText(), false);
    paintTabs();
}

void SourcePickerWindow::paintTabs() {
    const auto& state = sk::app().state();
    const bool dark = Root().ActualTheme() == ElementTheme::Dark;
    // Цвет подписи на выбранном сегменте зависит от темы: в тёмной мятный текст нечитаем на подложке.
    const std::wstring_view selected = state.highContrast ? L"SkAccentForeBrush"
                                       : dark             ? L"SkTextBrush"
                                                          : L"SkActiveForeBrush";
    for (const RadioButton& tab : {ScreenTab(), WindowTab(), RegionTab()}) {
        const bool on = tab.IsChecked() && tab.IsChecked().Value();
        tab.Foreground(sk::ui::brush(Root(), on ? selected : std::wstring_view{L"SkTextBrush"}));
    }
}

void SourcePickerWindow::showSummary() {
    const auto& state = sk::app().state();
    if (!state.source || state.source->status == sk::TargetStatus::Gone) {
        // Прежний объект не подменяется другим: его выбирают заново.
        line(SummaryTitle(), state.source ? L"Прежний источник недоступен" : L"Источник не выбран");
        line(SummaryDetails(), state.source ? L"Выберите, что записать." : L"");
        line(SummaryOutput(), L"");
    } else {
        line(SummaryTitle(), L"Выбрано: " + state.source->title);
        line(SummaryDetails(), state.source->details);
        line(SummaryOutput(), state.source->output);
    }
    MaskButton().IsEnabled(sk::app().canExecute(sk::Command::EditMasks));
}

}  // namespace winrt::Shtrihkadr::implementation
