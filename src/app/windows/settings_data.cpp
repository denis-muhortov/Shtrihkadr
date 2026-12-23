#include "pch.h"
#include "settings_sections.h"

#include "help_common.h"
#include "settings_diagnostics.h"
#include "settings_recovery.h"

namespace sk::prefs {
namespace {

using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;

class DataSection final : public Section, public std::enable_shared_from_this<DataSection> {
public:
    DataSection(StackPanel host, HWND window, FrameworkElement root)
        : form_(std::move(host)), window_(window), root_(std::move(root)) {}

    void build() {
        buildHistory();
        recovery_->build(form_, window_, root_);
        form_.heading(L"Диагностика");
        diagnostics_->build(form_, window_);
        buildAbout();
        form_.watch([this] { clear_.IsEnabled(app().history().size() > 0); });
    }

    void changed(AppChange change) override {
        form_.refresh();
        if (has(change, AppChange::Theme)) paintBrand();
        // Восстановление и удаление фрагментов заканчиваются изменением истории.
        if (has(change, AppChange::History) && shown_) recovery_->reload();
    }

    void shown() override {
        shown_ = true;
        recovery_->reload();
        paintBrand();
    }

    void hidden() override {
        shown_ = false;
        diagnostics_->close();
    }

private:
    void buildHistory() {
        form_.heading(L"История");
        form_.toggle({.title = L"Хранить историю", .id = L"SettingsHistory",
                      .hint = L"До 20 последних записей и снимков", .icon = Icon::History},
                     [] { return app().settings().historyEnabled; },
                     [](bool on) { app().updateSettings([on](Settings& s) { s.historyEnabled = on; }); });
        auto buttons = line(8);
        auto list = action(Icon::History, L"Открыть список", L"SettingsHistoryOpen",
                           [] { app().execute(Command::OpenHistory); });
        clear_ = action(Icon::Clear, L"Очистить историю", L"SettingsHistoryClear", [weak = weak_from_this()] {
            const auto self = weak.lock();
            if (!self) return;
            help::confirm(self->root_, L"Очистить историю?",
                          L"Строки исчезнут из списка. Файлы останутся на месте.", L"Очистить",
                          [] { app().clearHistory(); });
        });
        buttons.Children().Append(list);
        buttons.Children().Append(clear_);
        form_.add(buttons);
    }

    void buildAbout() {
        form_.heading(L"О программе");
        wordmark_ = Controls::Image();
        wordmark_.Width(162);
        wordmark_.Height(29);
        wordmark_.HorizontalAlignment(HorizontalAlignment::Left);
        Automation::AutomationProperties::SetName(wordmark_, L"Штрихкадр");
        form_.add(wordmark_);
        const auto version = form_.note(winrt::hstring{L"Версия " + help::versionText()});
        setId(version, L"SettingsVersion");
        auto manual = action(Icon::Help, L"Справка", L"SettingsHelp", [] { app().execute(Command::OpenHelp); });
        manual.HorizontalAlignment(HorizontalAlignment::Left);
        form_.add(manual);
    }

    void paintBrand() { help::showBrand(wordmark_, L"wordmark.svg", root_); }

    Form form_;
    HWND window_;
    FrameworkElement root_;
    std::shared_ptr<RecoveryList> recovery_ = std::make_shared<RecoveryList>();
    std::shared_ptr<DiagnosticsPanel> diagnostics_ = std::make_shared<DiagnosticsPanel>();
    Button clear_{nullptr};
    Controls::Image wordmark_{nullptr};
    bool shown_ = false;
};

}  // namespace

std::shared_ptr<Section> makeDataSection(const SectionContext& context) {
    auto section = std::make_shared<DataSection>(context.host, context.window, context.root);
    section->build();
    return section;
}

}  // namespace sk::prefs
