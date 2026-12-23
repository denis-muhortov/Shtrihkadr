#include "pch.h"
#include "settings_diagnostics.h"

#include <winrt/Windows.ApplicationModel.DataTransfer.h>

#include "../../core/base/text.h"
#include "../../engine/platform/journal.h"
#include "../../engine/platform/shell.h"
#include "../model/app_controller.h"
#include "../model/messages.h"
#include "../shell/dialogs.h"
#include "help_common.h"

namespace sk::prefs {
namespace {

using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;

constexpr std::size_t kTail = 96 * 1024;  // поле просмотра не справляется с мегабайтом текста

// Фоновый поток: чтение журнала с диска.
std::wstring buildReport() {
    std::string events = journalText();
    if (events.size() > kTail) {
        const std::size_t cut = events.find('\n', events.size() - kTail);
        events.erase(0, cut == std::string::npos ? events.size() - kTail : cut + 1);
    }
    std::wstring report = L"Штрихкадр " + help::versionText() + L"\r\n\r\n";
    if (events.empty()) return report + L"Журнал пока пуст.\r\n";
    for (const wchar_t c : toWide(events)) {
        if (c == L'\r') continue;
        if (c == L'\n') report += L'\r';
        report += c;
    }
    return report;
}

}  // namespace

void DiagnosticsPanel::build(Form& form, HWND window) {
    window_ = window;
    form.note(L"Журнал событий хранится только на этом компьютере. В нём нет названий окон, путей, "
              L"изображений, звука и нажатых клавиш.");
    open_ = action(Icon::Eye, L"Показать отчёт", L"SettingsReportShow", [weak = weak_from_this()] {
        if (const auto self = weak.lock()) self->open();
    });
    open_.HorizontalAlignment(HorizontalAlignment::Left);
    form.add(open_);

    preview_ = column(8);
    text_ = TextBox();
    text_.IsReadOnly(true);
    text_.AcceptsReturn(true);
    text_.TextWrapping(TextWrapping::NoWrap);
    text_.Height(220);
    text_.FontFamily(Media::FontFamily(L"Consolas"));
    text_.FontSize(12);
    ScrollViewer::SetHorizontalScrollBarVisibility(text_, ScrollBarVisibility::Auto);
    ScrollViewer::SetVerticalScrollBarVisibility(text_, ScrollBarVisibility::Auto);
    Automation::AutomationProperties::SetName(text_, L"Предварительный просмотр отчёта");
    setId(text_, L"SettingsReportText");
    preview_.Children().Append(text_);

    auto buttons = line(8);
    const auto weak = weak_from_this();
    auto copyButton = action(Icon::Copy, L"Копировать", L"SettingsReportCopy", [weak] {
        if (const auto self = weak.lock()) self->copy();
    });
    ui::describeElement(copyButton, L"Копировать отчёт");
    auto saveButton = action(Icon::Save, L"Сохранить в файл", L"SettingsReportSave", [weak] {
        if (const auto self = weak.lock()) self->save();
    });
    ui::describeElement(saveButton, L"Сохранить отчёт в файл");
    auto hideButton = action(Icon::EyeOff, L"Скрыть", L"SettingsReportHide", [weak] {
        const auto self = weak.lock();
        if (!self) return;
        self->close();
        self->open_.Focus(FocusState::Programmatic);
    });
    ui::describeElement(hideButton, L"Скрыть отчёт");
    buttons.Children().Append(copyButton);
    buttons.Children().Append(saveButton);
    buttons.Children().Append(hideButton);
    preview_.Children().Append(buttons);
    setVisible(preview_, false);
    form.add(preview_);
    status_ = form.note(L"");
    setId(status_, L"SettingsReportStatus");
    setVisible(status_, false);
}

void DiagnosticsPanel::close() {
    ++generation_;
    report_.clear();
    text_.Text(L"");
    setVisible(preview_, false);
    setVisible(open_, true);
    open_.IsEnabled(true);
    say(L"");
}

void DiagnosticsPanel::open() {
    const int generation = ++generation_;
    open_.IsEnabled(false);
    say(L"Читаем журнал…");
    const auto report = std::make_shared<std::wstring>();
    app().background([report] { *report = buildReport(); },
                     [weak = weak_from_this(), report, generation] {
                         const auto self = weak.lock();
                         if (self && generation == self->generation_) self->show(std::move(*report));
                     });
}

void DiagnosticsPanel::show(std::wstring report) {
    report_ = std::move(report);
    text_.Text(winrt::hstring{report_});
    setVisible(preview_, true);
    setVisible(open_, false);
    say(L"");
    text_.Focus(FocusState::Programmatic);
}

void DiagnosticsPanel::copy() {
    namespace transfer = winrt::Windows::ApplicationModel::DataTransfer;
    try {
        transfer::DataPackage package;
        package.SetText(winrt::hstring{report_});
        transfer::Clipboard::SetContent(package);
        transfer::Clipboard::Flush();  // текст остаётся в буфере и после выхода из программы
        say(L"Отчёт скопирован.");
    } catch (winrt::hresult_error const&) {
        say(L"Буфер обмена занят другой программой.");
    }
}

void DiagnosticsPanel::save() {
    const auto path = pickReportPath(window_);
    if (!path) return;
    const int generation = generation_;
    const auto error = std::make_shared<Error>();
    app().backgroundFiles([error, file = *path, data = toUtf8(report_)] { *error = writeFileAtomic(file, data); },
                          [weak = weak_from_this(), error, generation] {
                              const auto self = weak.lock();
                              if (!self || generation != self->generation_) return;
                              self->say(*error ? errorText(*error) + L"." : std::wstring(L"Отчёт сохранён."));
                          });
}

void DiagnosticsPanel::say(std::wstring_view message) {
    status_.Text(winrt::hstring{message});
    setVisible(status_, !message.empty());
    ui::announce(status_, message);
}

}  // namespace sk::prefs
