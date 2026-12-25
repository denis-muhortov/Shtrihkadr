#include "pch.h"
#include "SettingsWindow.xaml.h"
#if __has_include("SettingsWindow.g.cpp")
#include "SettingsWindow.g.cpp"
#endif

#include "../controls/ui_kit.h"
#include "help_common.h"

namespace winrt::Shtrihkadr::implementation {
namespace {

using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;

constexpr double kNarrow = 700;

struct Entry {
    const wchar_t* title;
    const wchar_t* id;
    sk::Icon icon;
};
// Порядок совпадает с sk::SettingsSection.
constexpr Entry kEntries[] = {
    {L"Общие", L"SettingsNavGeneral", sk::Icon::Settings},
    {L"Сохранение", L"SettingsNavStorage", sk::Icon::Folder},
    {L"Запись", L"SettingsNavRecording", sk::Icon::Video},
    {L"Звук", L"SettingsNavAudio", sk::Icon::Speaker},
    {L"Снимки", L"SettingsNavShots", sk::Icon::Screenshot},
    {L"Курсор и рисунки", L"SettingsNavLook", sk::Icon::Sliders},
    {L"Клавиши", L"SettingsNavKeys", sk::Icon::Hotkey},
    {L"Данные и помощь", L"SettingsNavData", sk::Icon::Info},
};

void display(UIElement const& element, bool visible) {
    element.Visibility(visible ? Visibility::Visible : Visibility::Collapsed);
}

Media::Animation::DoubleAnimation animation(DependencyObject const& target, const wchar_t* property, double from,
                                            double to, int milliseconds) {
    Media::Animation::DoubleAnimation result;
    result.From(from);
    result.To(to);
    result.Duration(DurationHelper::FromTimeSpan(std::chrono::milliseconds(milliseconds)));
    Media::Animation::CubicEase ease;
    ease.EasingMode(Media::Animation::EasingMode::EaseOut);
    result.EasingFunction(ease);
    Media::Animation::Storyboard::SetTarget(result, target);
    Media::Animation::Storyboard::SetTargetProperty(result, property);
    return result;
}

}  // namespace

void SettingsWindow::init(std::function<void(sk::SettingsSection)> choose,
                          std::function<void(bool)> contentShown) {
    choose_ = std::move(choose);
    contentShown_ = std::move(contentShown);
    buildNavigation();
    markShift_ = Media::TranslateTransform();
    NavMark().RenderTransform(markShift_);
    hostShift_ = Media::TranslateTransform();
    SectionHost().RenderTransform(hostShift_);
    NavList().SizeChanged([this](auto&&, auto&&) { moveMark(false); });  // раскладка, крупный текст
    sk::ui::describeElement(BackButton(), L"Назад к разделам");
    BackButton().Click([this](auto&&, auto&&) {
        listOpen_ = true;
        arrange();
        Root().UpdateLayout();  // скрытый пункт ещё не принимает фокус
        moveMark(false);
        focusNav(current_);
    });
    Root().SizeChanged([this](auto&&, SizeChangedEventArgs const& e) {
        const bool narrow = e.NewSize().Width < kNarrow;
        if (narrow == narrow_) return;
        narrow_ = narrow;
        listOpen_ = false;  // при сужении остаётся то, что человек читал
        arrange();
    });
}

void SettingsWindow::buildNavigation() {
    int index = 0;
    for (const Entry& entry : kEntries) {
        Item item;
        item.button = Primitives::ToggleButton();
        item.button.Style(sk::ui::style(L"SkSettingsNav"));

        StackPanel content;
        content.Orientation(Orientation::Horizontal);
        content.Spacing(10);
        content.Children().Append(sk::makeIcon(entry.icon, 20));
        item.title = TextBlock();  // без стиля: цвет выбранной кнопки задаёт шаблон
        item.title.Text(entry.title);
        item.title.VerticalAlignment(VerticalAlignment::Center);
        content.Children().Append(item.title);
        const auto chevron = sk::makeIcon(sk::Icon::ChevronRight, 16);
        chevron.VerticalAlignment(VerticalAlignment::Center);
        display(chevron, false);
        content.Children().Append(chevron);
        item.chevron = chevron;
        item.button.Content(content);

        sk::ui::describeElement(item.button, entry.title);
        Automation::AutomationProperties::SetAutomationId(item.button, entry.id);
        item.button.Click([this, section = static_cast<sk::SettingsSection>(index)](auto&&, auto&&) {
            listOpen_ = false;
            choose_(section);
            if (!narrow_) return;
            Root().UpdateLayout();
            BackButton().Focus(FocusState::Programmatic);  // список разделов скрылся
        });
        NavList().Children().Append(item.button);
        items_.push_back(std::move(item));
        ++index;
    }
}

void SettingsWindow::select(sk::SettingsSection section) {
    const bool fresh = !shown_ || section != current_ || listOpen_;
    shown_ = true;
    current_ = section;
    listOpen_ = false;
    SectionTitle().Text(kEntries[static_cast<std::size_t>(section)].title);
    mark();
    arrange();
    moveMark(true);
    Scroller().ChangeView(nullptr, 0.0, nullptr, true);
    if (fresh) appear();
}

void SettingsWindow::moveMark(bool animate) {
    const auto index = static_cast<std::size_t>(current_);
    if (index >= items_.size()) return;
    const auto& button = items_[index].button;
    if (button.ActualHeight() <= 0) {  // раскладки ещё нет: поставит SizeChanged списка
        NavMark().Opacity(0);
        markY_ = -1;
        return;
    }
    const auto at = button.TransformToVisual(NavList()).TransformPoint({0, 0});
    const double y = at.Y + (button.ActualHeight() - NavMark().Height()) / 2;
    NavMark().Opacity(1);
    if (y == markY_) return;
    if (markSlide_) markSlide_.Stop();
    markShift_.Y(y);
    if (animate && markY_ >= 0 && !sk::app().state().reducedMotion) {
        auto slide = animation(markShift_, L"Y", markY_, y, 180);
        slide.FillBehavior(Media::Animation::FillBehavior::Stop);
        markSlide_ = Media::Animation::Storyboard();
        markSlide_.Children().Append(slide);
        markSlide_.Begin();
    }
    markY_ = y;
}

// Содержимое раздела проявляется и чуть поднимается; при уменьшенном движении — сразу.
void SettingsWindow::appear() {
    if (sk::app().state().reducedMotion) return;
    Media::Animation::Storyboard board;
    board.Children().Append(animation(SectionHost(), L"Opacity", 0, 1, 140));
    board.Children().Append(animation(hostShift_, L"Y", 8, 0, 140));
    board.Begin();
}

void SettingsWindow::focusNav(sk::SettingsSection section) {
    const auto index = static_cast<std::size_t>(section);
    if (index < items_.size()) items_[index].button.Focus(FocusState::Programmatic);
}

// Выбранный раздел отличается подложкой и жирной подписью.
void SettingsWindow::mark() {
    for (std::size_t i = 0; i < items_.size(); ++i) {
        const bool on = i == static_cast<std::size_t>(current_);
        items_[i].button.IsChecked(on);
        items_[i].title.FontWeight(Windows::UI::Text::FontWeight{static_cast<std::uint16_t>(on ? 600 : 400)});
    }
}

void SettingsWindow::arrange() {
    const bool list = narrow_ && listOpen_;
    display(NavPane(), !narrow_ || list);
    display(ContentPane(), !list);
    // Обычная ширина списка задана в разметке, а крупный текст Windows её увеличивает.
    NavColumn().Width(narrow_ ? GridLength{list ? 1.0 : 0.0, list ? GridUnitType::Star : GridUnitType::Pixel}
                              : GridLength{1.0, GridUnitType::Auto});
    ContentColumn().Width(list ? GridLength{0.0, GridUnitType::Pixel} : GridLength{1.0, GridUnitType::Star});
    display(BackButton(), narrow_ && !list);
    for (const Item& item : items_) display(item.chevron, narrow_);
    if (content_ == !list) return;
    content_ = !list;
    contentShown_(content_);
}

void SettingsWindow::paintBrand() {
    sk::help::showBrand(BrandMark(), sk::help::themedBrand(L"mark-small.svg", L"mark-small.svg", L"mark-mono.svg"),
                        Root());
}

}  // namespace winrt::Shtrihkadr::implementation
