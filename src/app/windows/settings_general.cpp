#include "pch.h"
#include "settings_sections.h"

#include "../../engine/platform/autostart.h"
#include "../../engine/platform/shell.h"
#include "../model/messages.h"

namespace sk::prefs {
namespace {

using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;

// Автозапуск читается из реестра в фоне: в настройках программы он не хранится.
class GeneralSection final : public Section, public std::enable_shared_from_this<GeneralSection> {
public:
    explicit GeneralSection(StackPanel host) : form_(std::move(host)) {}

    void build() {
        buildAutostart();
        form_.segments({.title = L"После входа в Windows", .id = L"SettingsLoginPanel"},
                       {{L"Показывать панель", L"Panel"}, {L"Только значок в трее", L"Tray"}},
                       [] { return app().settings().general.showPanelAtLogin ? 0 : 1; },
                       [](int index) {
                           app().updateSettings([index](Settings& s) { s.general.showPanelAtLogin = index == 0; });
                       });
        form_.heading(L"Панель");
        form_.toggle({.title = L"Поверх окон", .id = L"SettingsTopmost", .icon = Icon::Pin},
                     [] { return app().settings().general.alwaysOnTop; },
                     [](bool on) { app().updateSettings([on](Settings& s) { s.general.alwaysOnTop = on; }); });
        form_.toggle({.title = L"Запоминать положение панели", .id = L"SettingsRememberPosition"},
                     [] { return app().settings().general.rememberPosition; },
                     [](bool on) { app().updateSettings([on](Settings& s) { s.general.rememberPosition = on; }); });
        form_.heading(L"Вид");
        form_.segments({.title = L"Тема", .id = L"SettingsTheme"},
                       {{L"Как в Windows", L"System", Icon::SystemTheme},
                        {L"Светлая", L"Light", Icon::Sun},
                        {L"Тёмная", L"Dark", Icon::Moon}},
                       [] { return static_cast<int>(app().settings().general.theme); },
                       [](int index) {
                           app().updateSettings(
                               [index](Settings& s) { s.general.theme = static_cast<ThemeChoice>(index); });
                       });
    }

    void changed(AppChange) override { form_.refresh(); }
    // Пользователь мог изменить «Автозагрузку» Windows, пока окно было закрыто.
    void shown() override { readAutostart(); }
    void activated() override { readAutostart(); }

private:
    void buildAutostart() {
        autostart_ = ToggleSwitch();
        autostart_.MinWidth(0);
        autostart_.MinHeight(36);
        autostart_.OnContent(winrt::box_value(L"Вкл."));
        autostart_.OffContent(winrt::box_value(L"Выкл."));
        autostart_.IsEnabled(false);
        form_.row({.title = L"Запускать при входе в Windows", .id = L"SettingsAutostart", .icon = Icon::Startup},
                  autostart_);
        problem_ = form_.warning();
        openStartup_ = action(Icon::ExternalLink, L"Открыть «Автозагрузку»", L"SettingsOpenStartup",
                              [] { openSettingsUri(L"ms-settings:startupapps"); });
        openStartup_.HorizontalAlignment(HorizontalAlignment::Left);
        setVisible(openStartup_, false);
        form_.add(openStartup_);
        autostart_.Toggled([weak = weak_from_this()](auto&&, auto&&) {
            const auto self = weak.lock();
            if (self && !Form::refreshing()) self->writeAutostart(self->autostart_.IsOn());
        });
    }

    void readAutostart() {
        if (writing_) return;  // запись сама прочтёт состояние
        const int generation = ++generation_;
        const auto state = std::make_shared<AutostartState>(AutostartState::Off);
        app().background([state] { *state = autostartState(); },
                         [weak = weak_from_this(), state, generation] {
                             const auto self = weak.lock();
                             if (self && generation == self->generation_) self->showAutostart(*state, {});
                         });
    }

    // На время записи переключатель не отключается: фокус клавиатуры ушёл бы на соседний элемент.
    void writeAutostart(bool on) {
        if (writing_) return;
        writing_ = true;
        const int generation = ++generation_;
        const auto state = std::make_shared<AutostartState>(AutostartState::Off);
        const auto error = std::make_shared<Error>();
        app().background(
            [on, state, error] {
                *error = setAutostart(on);
                *state = autostartState();
            },
            [weak = weak_from_this(), state, error, generation, on] {
                const auto self = weak.lock();
                if (!self) return;
                self->writing_ = false;
                if (generation != self->generation_) return;
                // Переключили ещё раз, пока писали: последнее решение важнее.
                if (self->autostart_.IsOn() != on) self->writeAutostart(!on);
                else self->showAutostart(*state, *error);
            });
    }

    void showAutostart(AutostartState state, const Error& error) {
        const bool blocked = state == AutostartState::DisabledByWindows;
        Form::quietly([&] { autostart_.IsOn(state == AutostartState::On); });
        autostart_.IsEnabled(!blocked);
        if (blocked) problem_.show(L"Отключено в настройках Windows");
        else if (error) problem_.show(L"Не удалось изменить автозапуск: " + errorText(error) + L".");
        else problem_.show(L"");
        setVisible(openStartup_, blocked);
    }

    Form form_;
    ToggleSwitch autostart_{nullptr};
    Warning problem_;
    Button openStartup_{nullptr};
    int generation_ = 0;
    bool writing_ = false;
};

}  // namespace

std::shared_ptr<Section> makeGeneralSection(const SectionContext& context) {
    auto section = std::make_shared<GeneralSection>(context.host);
    section->build();
    return section;
}

}  // namespace sk::prefs
