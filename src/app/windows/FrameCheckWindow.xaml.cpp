#include "pch.h"
#include "FrameCheckWindow.xaml.h"
#if __has_include("FrameCheckWindow.g.cpp")
#include "FrameCheckWindow.g.cpp"
#endif

#include <cmath>

#include "../controls/ui_kit.h"
#include "../model/app_controller.h"
#include "card_wrap.h"

namespace winrt::Shtrihkadr::implementation {

using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;

void FrameCheckWindow::init(std::function<void()> close) {
    const auto button = [](sk::Icon icon, const wchar_t* title, const wchar_t* style, const wchar_t* id,
                           std::function<void()> run) {
        auto made = sk::ui::textButton(icon, title, style, std::move(run));
        Automation::AutomationProperties::SetAutomationId(made, id);
        sk::ui::describeElement(made, title);
        return made;
    };
    resume_ = button(sk::Icon::Resume, L"Продолжить", L"SkAccentButton", L"FrameCheckResume",
                     [] { sk::app().execute(sk::Command::TogglePause); });
    refresh_ = button(sk::Icon::Refresh, L"Обновить", L"SkTextButton", L"FrameCheckRefresh",
                      [] { sk::app().refreshFrameCheck(); });
    stop_ = button(sk::Icon::Stop, L"Остановить и сохранить", L"SkTextButton", L"FrameCheckStop",
                   [] { sk::app().execute(sk::Command::StopRecording); });
    close_ = button(sk::Icon::Close, L"Закрыть", L"SkTextButton", L"FrameCheckClose", std::move(close));
    sk::ui::describeElement(close_, L"Закрыть", L"Esc");

    // «Продолжить» есть в ряду только на паузе: скрытая кнопка оставила бы в нём пустой промежуток.
    row_ = sk::card::makeWrapPanel(8);
    for (const auto& item : {refresh_, stop_, close_}) row_.Children().Append(item);
    Actions().Child(row_);
}

std::wstring FrameCheckWindow::stateText() const {
    switch (sk::app().state().recorder.state) {
    case sk::SessionState::Paused: return L"Запись на паузе. Проверьте кадр и продолжите";
    case sk::SessionState::Recording: return L"Идёт запись";
    default: return {};
    }
}

void FrameCheckWindow::refreshActions() {
    const bool paused = sk::app().state().recorder.state == sk::SessionState::Paused;
    std::uint32_t index = 0;
    const bool present = row_.Children().IndexOf(resume_, index);
    if (paused && !present) row_.Children().InsertAt(0, resume_);
    if (!paused && present) row_.Children().RemoveAt(index);

    sk::ui::describeElement(resume_, L"Продолжить", sk::ui::hotkeyOf(sk::Command::TogglePause));
    resume_.IsEnabled(sk::app().canExecute(sk::Command::TogglePause));
    sk::ui::describeElement(stop_, L"Остановить и сохранить", sk::ui::hotkeyOf(sk::Command::StopRecording));
    stop_.IsEnabled(sk::app().canExecute(sk::Command::StopRecording));

    const std::wstring state = stateText();
    Status().Text(hstring{state});
    Status().Visibility(state.empty() ? Visibility::Collapsed : Visibility::Visible);
}

void FrameCheckWindow::showFrame(const sk::Image& picture) {
    const auto root = Root().XamlRoot();
    const double scale = root ? root.RasterizationScale() : 1.0;
    // Не крупнее пикселя в пиксель; при сужении окна прежний растр сжимается до нового расчёта.
    Picture().MaxWidth(picture.size.w / scale);
    Picture().MaxHeight(picture.size.h / scale);
    Picture().Source(sk::ui::toBitmap(picture));
    Picture().Visibility(Visibility::Visible);
    Trouble().Visibility(Visibility::Collapsed);
    problem_.clear();
}

void FrameCheckWindow::showProblem(const std::wstring& text) {
    const bool changed = text != problem_;
    problem_ = text;
    Problem().Text(hstring{text});
    Trouble().Visibility(Visibility::Visible);
    Picture().Visibility(Visibility::Collapsed);
    Picture().Source(nullptr);
    if (changed && Root().IsLoaded()) sk::ui::announce(close_, text);
}

void FrameCheckWindow::clearFrame() {
    Picture().Source(nullptr);
    Picture().Visibility(Visibility::Collapsed);
    Trouble().Visibility(Visibility::Collapsed);
    Problem().Text(L"");
    problem_.clear();
}

sk::SizeI FrameCheckWindow::stageSize() {
    const auto root = Root().XamlRoot();
    if (!root) return {};
    const double scale = root.RasterizationScale();
    return {static_cast<int>(std::floor(Stage().ActualWidth() * scale)),
            static_cast<int>(std::floor(Stage().ActualHeight() * scale))};
}

void FrameCheckWindow::focusDefault() {
    Root().UpdateLayout();  // только что вставленная в ряд кнопка иначе не примет фокус
    std::uint32_t index = 0;
    const bool resume = row_.Children().IndexOf(resume_, index) && resume_.IsEnabled();
    (resume ? resume_ : close_).Focus(FocusState::Programmatic);
}

void FrameCheckWindow::announceShown() {
    std::wstring message = L"Проверьте кадр";
    for (const std::wstring& part : {stateText(), problem_})
        if (!part.empty()) message.append(L". ").append(part);
    sk::ui::announce(close_, message);
}

}  // namespace winrt::Shtrihkadr::implementation
