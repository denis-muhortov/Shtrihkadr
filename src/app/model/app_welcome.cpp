// Карточки при запуске: что не готово, первая подсказка, автозапуск, занятые сочетания.
#include "app_core.h"

#include "../../engine/platform/autostart.h"
#include "messages.h"

namespace sk {
namespace {

// Две последние части пути: где искать файлы, понятно и без полного адреса.
std::wstring shortFolder(const std::filesystem::path& path) {
    const std::filesystem::path parent = path.parent_path().filename();
    return parent.empty() ? path.wstring() : (parent / path.filename()).wstring();
}

// Установщик уже показывал флажок автозапуска.
bool installerAskedAutostart() {
    DWORD value = 0, size = sizeof(value);
    return RegGetValueW(HKEY_CURRENT_USER, L"Software\\Shtrihkadr", L"AutostartAsked", RRF_RT_REG_DWORD, nullptr,
                        &value, &size) == ERROR_SUCCESS && value != 0;
}

void markAutostartAsked(AppController& app) {
    app.updateSettings([](Settings& s) { s.general.autostartAsked = true; });
}

void enableAutostart(AppController& app) {
    const auto error = std::make_shared<Error>();
    app.background([error] { *error = setAutostart(true); }, [&app, error] {
        if (!*error) return;
        CardContent card;
        card.kind = CardKind::Error;
        card.tag = "autostart";
        card.title = L"Автозапуск не включён";
        card.text = errorText(*error) + L".";
        card.actions.push_back({L"Настройки", Icon::Settings, [&app] {
                                    app.windows().showSettings(static_cast<int>(SettingsSection::General));
                                }, true});
        card.actions.push_back({L"Закрыть", Icon::Close, {}});
        app.windows().showCard(std::move(card));
    });
}

// Вопрос для тех, кому его не задал установщик (тихое обновление, копия без установки, пакет Store).
// Уже включённый или выключенный в Windows автозапуск — тоже ответ: тогда не спрашиваем.
void offerAutostart(AppController& app) {
    if (app.settings().general.autostartAsked) return;
    const auto ask = std::make_shared<bool>(false);
    const auto check = [ask] { *ask = !installerAskedAutostart() && autostartState() == AutostartState::Off; };
    app.background(check, [&app, ask] {
        if (app.settings().general.autostartAsked) return;
        markAutostartAsked(app);  // сразу: карточку закрывают и крестиком, а спросить нужно один раз
        if (!*ask) return;
        CardContent card;
        card.tag = "autostart";
        card.title = L"Запускать вместе с Windows?";
        card.text = L"Штрихкадр будет готов сразу после входа. Это можно изменить в настройках.";
        card.actions.push_back({L"Да, запускать", Icon::Startup, [&app] { enableAutostart(app); }, true});
        card.actions.push_back({L"Не нужно", Icon::Close, {}});
        app.windows().showCard(std::move(card));
    });
}

}  // namespace

void AppCore::showStartupCards() {
    if (!recorder_) {
        CardContent card;
        card.kind = CardKind::Error;
        card.tag = "engine";
        card.title = L"Запись недоступна";
        card.text = L"Не удалось подготовить видеокарту или компоненты Windows. Перезапустите программу. "
                    L"Если не поможет, обновите драйвер видеокарты. Снимки и настройки работают.";
        card.actions.push_back({L"Диагностика", Icon::Info, [this] {
                                    windows_->showSettings(static_cast<int>(SettingsSection::Data));
                                }, true, true});
        card.actions.push_back({L"Выйти", Icon::Exit, [this] { execute(Command::Exit); }});
        windows_->showCard(std::move(card));
    }
    if (state_.panelVisible) showPanelCards();
    offerRecovery();
}

void AppCore::showPanelCards() {
    if (!std::exchange(panelCardsDue_, false)) return;
    if (!settings_.general.firstRunDone) {
        CardContent card;
        card.tag = "welcome";
        card.title = L"Выберите, что записать";
        card.text = L"Звук и микрофон включаются отдельно.\n\nВидео: " + shortFolder(folder(MediaKind::Video)) +
                    L"\nСнимки: " + shortFolder(folder(MediaKind::Shot));
        const auto done = [this] { updateSettings([](Settings& s) { s.general.firstRunDone = true; }); };
        // Вопрос об автозапуске — следующей карточкой. После других действий человек занят: спросим в другой раз.
        card.actions.push_back({L"Понятно", Icon::Check, [this, done] {
                                    done();
                                    offerAutostart(*this);
                                }, true});
        card.actions.push_back({L"Попробовать снимок", Icon::Screenshot,
                                [this, done] { done(); execute(Command::ShotRegion); }});
        card.actions.push_back({L"Выбрать папку", Icon::Folder,
                                [this, done] { done(); execute(Command::OpenFolderSettings); }});
        windows_->showCard(std::move(card));
    } else {
        offerAutostart(*this);
    }
    std::wstring busy;
    for (std::size_t i = 0; i < kHotkeyCount; ++i) {
        const auto command = static_cast<HotkeyCommand>(i);
        if (!hotkeyBusy(command)) continue;
        if (!busy.empty()) busy += L"\n";
        busy += hotkeyText(settings_.hotkeys[i]) + L" — " + hotkeyTitle(command);
    }
    if (!busy.empty()) {
        CardContent card;
        card.kind = CardKind::Attention;
        card.tag = "hotkeys";
        card.title = L"Сочетание занято";
        card.text = busy + L"\n\nОстальные сочетания работают.";
        card.actions.push_back({L"Изменить", Icon::Hotkey, [this] { execute(Command::OpenHotkeySettings); }, true});
        card.actions.push_back({L"Закрыть", Icon::Close, {}});
        windows_->showCard(std::move(card));
    }
}

}  // namespace sk
