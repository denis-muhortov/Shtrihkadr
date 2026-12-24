#include "pch.h"
#include "HistoryWindow.xaml.h"
#if __has_include("HistoryWindow.g.cpp")
#include "HistoryWindow.g.cpp"
#endif

#include "../controls/ui_kit.h"
#include "../model/app_controller.h"
#include "help_common.h"

namespace winrt::Shtrihkadr::implementation {
namespace {

using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;

struct Entry {
    const wchar_t* title;
    const wchar_t* id;
    sk::Icon icon;
};
// Порядок совпадает с sk::HistoryFilter.
constexpr Entry kFilters[] = {
    {L"Все", L"HistoryFilterAll", sk::Icon::History},
    {L"Видео", L"HistoryFilterVideos", sk::Icon::FileVideo},
    {L"Снимки", L"HistoryFilterShots", sk::Icon::FileImage},
};

void display(UIElement const& element, bool visible) {
    element.Visibility(visible ? Visibility::Visible : Visibility::Collapsed);
}

}  // namespace

void HistoryWindow::init(std::function<void(sk::HistoryFilter)> choose) {
    int index = 0;
    for (const Entry& entry : kFilters) {
        Primitives::ToggleButton button;
        button.Style(sk::ui::style(L"SkIconToggle"));
        button.Padding({12, 8, 12, 8});
        StackPanel content;
        content.Orientation(Orientation::Horizontal);
        content.Spacing(8);
        content.Children().Append(sk::makeIcon(entry.icon, 16));
        TextBlock title;
        title.Text(entry.title);
        content.Children().Append(title);
        const auto mark = sk::makeIcon(sk::Icon::Check, 16);  // выбор виден не только по подложке
        content.Children().Append(mark);
        button.Content(content);
        sk::ui::describeElement(button, std::wstring(L"Показать: ") + entry.title);
        Automation::AutomationProperties::SetAutomationId(button, entry.id);
        button.Click([this, choose, filter = static_cast<sk::HistoryFilter>(index)](auto&&, auto&&) {
            showFilter(filter);  // повторный щелчок не должен снимать выбор
            choose(filter);
        });
        Filters().Children().Append(button);
        filters_.push_back({button, mark});
        ++index;
    }
    sk::ui::setTip(VideoFolder(), L"Открыть папку с видео", true);
    sk::ui::setTip(ShotFolder(), L"Открыть папку со снимками", true);
    sk::ui::setTip(EmptySettings(), L"Включить историю в настройках", true);
    VideoFolder().Click([](auto&&, auto&&) { sk::app().execute(sk::Command::OpenVideoFolder); });
    ShotFolder().Click([](auto&&, auto&&) { sk::app().execute(sk::Command::OpenShotFolder); });
    EmptySettings().Click([](auto&&, auto&&) {
        sk::app().windows().showSettings(static_cast<int>(sk::SettingsSection::Data));
    });
}

void HistoryWindow::showFilter(sk::HistoryFilter filter) {
    for (std::size_t i = 0; i < filters_.size(); ++i) {
        const bool on = i == static_cast<std::size_t>(filter);
        filters_[i].button.IsChecked(on);
        display(filters_[i].mark, on);
    }
}

void HistoryWindow::focusFilter(sk::HistoryFilter filter) {
    const auto index = static_cast<std::size_t>(filter);
    if (index < filters_.size()) filters_[index].button.Focus(FocusState::Programmatic);
}

void HistoryWindow::showEmpty(sk::HistoryFilter filter, bool empty, bool historyEnabled) {
    display(Empty(), empty);
    display(Scroller(), !empty);
    if (!empty) return;
    hstring text = filter == sk::HistoryFilter::Videos   ? L"Записей пока нет. Нажмите «Запись» на панели."
                   : filter == sk::HistoryFilter::Shots  ? L"Снимков пока нет. Нажмите камеру на панели."
                                                         : L"Здесь появятся последние 20 записей и снимков.";
    if (!historyEnabled) text = L"История отключена. Новые файлы сохраняются, но в список не попадают.";
    EmptyText().Text(text);
    display(EmptySettings(), !historyEnabled);
}

void HistoryWindow::paintBrand() {
    sk::help::showBrand(EmptyBrand(),
                        sk::help::themedBrand(L"stacked-light.svg", L"stacked-dark.svg", L"logo-mono.svg"), Root());
}

}  // namespace winrt::Shtrihkadr::implementation
