#include "app_core.h"

#undef GetCurrentTime  // макрос winbase.h мешает Storyboard::GetCurrentTime
#include <winrt/Microsoft.UI.Xaml.h>

#include "../../core/base/text.h"
#include "../../engine/platform/journal.h"
#include "../../engine/platform/shell.h"
#include "messages.h"
#include "stores.h"

namespace sk {

AppController& AppController::instance() {
    // Не уничтожается: деструкторы статических объектов работают уже без апартамента WinRT.
    // Ресурсы освобождает quit().
    static auto* core = new AppCore();
    return *core;
}

void AppCore::start(std::unique_ptr<AppWindows> windows, bool atLogin) {
    queue_ = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
    windows_ = std::move(windows);
    settings_ = loadSettings();
    history_ = loadHistory();
    state_.pinned = settings_.general.alwaysOnTop;
    state_.compact = settings_.panel.compact;
    state_.speaker = settings_.audio.speaker;
    state_.microphone = settings_.audio.rememberMicrophone && settings_.audio.microphone;
    journal("app.start", atLogin ? "login" : "user");

    connectSystem();
    createServices();
    refreshAppearance();
    refreshMode();

    state_.panelVisible = !atLogin || settings_.general.showPanelAtLogin;
    // После входа в Windows панель появляется, не отбирая фокус у того, что открыл пользователь.
    if (state_.panelVisible) windows_->showPanel(!atLogin);
    notify(AppChange::All);
    showStartupCards();
}

void AppCore::connectSystem() {
    SystemEvents::Handlers on;
    on.hotkey = [this](int index) { onHotkey(index); };
    on.trayClick = [this] { execute(Command::ShowPanel); };
    on.trayMenu = [this](POINT at) { showTrayMenu(at); };
    on.taskbarCreated = [this] { if (tray_) { tray_->recreate(); refreshTray(); } };
    // События Windows в журнале объясняют, что происходило с программой, пока ею не пользовались.
    on.displayChanged = [this] { journal("system.display"); post([this] { onDisplayChanged(); }); };
    on.appearanceChanged = [this] { refreshAppearance(); };
    on.sessionLocked = [this](bool locked) {
        journal("system.session", locked ? "locked" : "unlocked");
        setAway(locked_, locked);
        if (recorder_) recorder_->onSessionLocked(locked);
    };
    on.suspended = [this](bool suspended) {
        journal("system.power", suspended ? "suspend" : "resume");
        setAway(asleep_, suspended);
        if (recorder_) recorder_->onSuspend(suspended);
    };
    on.remote = [this](RemoteCommand command) {
        if (command == RemoteCommand::Show) execute(Command::ShowPanel);
        else if (command == RemoteCommand::Quit && !active()) leave();
    };
    on.busy = [this] { return active(); };
    on.unsaved = [this] { return heldShots() > 0 || saving_ > 0; };
    on.endSession = [this] { endSession(); };
    events_ = std::make_unique<SystemEvents>(std::move(on));
    tray_ = std::make_unique<Tray>(events_->hwnd(), SystemEvents::kTrayMessage);
    hotkeys_ = std::make_unique<HotkeyRegistrar>(events_->hwnd());
    hotkeys_->apply(settings_.hotkeys);
}

void AppCore::createServices() {
    shotWork_ = std::make_unique<WorkQueue>(WorkQueue::Apartment::Multi);
    longWork_ = std::make_unique<WorkQueue>(WorkQueue::Apartment::Multi);
    fileWork_ = std::make_unique<WorkQueue>(WorkQueue::Apartment::Single);
    viewWork_ = std::make_unique<WorkQueue>(WorkQueue::Apartment::Multi);
    diskWork_ = std::make_unique<WorkQueue>(WorkQueue::Apartment::Multi);
    recoverWork_ = std::make_unique<WorkQueue>(WorkQueue::Apartment::Multi);

    // События приходят из потоков рекордера.
    RecorderEvents events;
    events.changed = [this] {
        post([this] {
            refreshMode();
            notify(AppChange::Mode | AppChange::Audio | AppChange::Masks);
            offerFrameCheck();
        });
    };
    events.notice = [this](Notice notice) { post([this, notice] { onNotice(notice); }); };
    events.finished = [this](RecordResult result) {
        auto shared = std::make_shared<RecordResult>(std::move(result));
        {
            const std::lock_guard lock(finishedMutex_);
            finished_ = shared;
        }
        post([this, shared] {
            {
                const std::lock_guard lock(finishedMutex_);
                finished_.reset();
            }
            onFinished(std::move(*shared));
        });
    };
    events.aborted = [this](Error error) { post([this, error] { onAborted(error); }); };
    recorder_ = Recorder::create(std::move(events));

    ink_ = InkController::create();
    ink_->published = [this](std::shared_ptr<const std::vector<InkShape>> shapes) {
        inkShapes_ = std::move(shapes);
        if (recorder_) recorder_->setInk(inkShapes_);
        syncShotContext();
    };
    ink_->changed = [this] {
        state_.tool = ink_->tool();
        notify(AppChange::Drawing);
    };
    ink_->exitRequested = [this] {
        ink_->returnFocus();
        setDrawing(false);
    };

    withShots([](ShotService&) {});  // прогреть заранее: первый снимок не должен ждать видеокарту

    tick_ = queue_.CreateTimer();
    tick_.Interval(std::chrono::milliseconds(100));
    tick_.Tick([this](auto&&, auto&&) {
        if (!recorder_) return;
        state_.recorder = recorder_->status();
        refreshTray();
        notify(AppChange::Tick);
    });
    saveTimer_ = queue_.CreateTimer();
    saveTimer_.Interval(std::chrono::milliseconds(400));
    saveTimer_.IsRepeating(false);
    saveTimer_.Tick([this](auto&&, auto&&) { flush(); });
}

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
        card.text = L"Звук и микрофон включаются отдельно.\n\nВидео: " + folder(MediaKind::Video).wstring() +
                    L"\nСнимки: " + folder(MediaKind::Shot).wstring();
        const auto done = [this] { updateSettings([](Settings& s) { s.general.firstRunDone = true; }); };
        card.actions.push_back({L"Понятно", Icon::Check, done, true});
        card.actions.push_back({L"Попробовать снимок", Icon::Screenshot,
                                [this, done] { done(); execute(Command::ShotRegion); }});
        card.actions.push_back({L"Выбрать папку", Icon::Folder,
                                [this, done] { done(); execute(Command::OpenFolderSettings); }});
        windows_->showCard(std::move(card));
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

int AppCore::subscribe(Listener listener) {
    const int token = nextToken_++;
    listeners_.emplace_back(token, listener);
    listener(AppChange::All);
    return token;
}

void AppCore::unsubscribe(int token) {
    std::erase_if(listeners_, [token](const auto& entry) { return entry.first == token; });
}

void AppCore::notify(AppChange change) {
    // Слушатель может отписаться или закрыть окно прямо во время вызова.
    const auto copy = listeners_;
    for (const auto& [token, listener] : copy) {
        const bool alive = std::any_of(listeners_.begin(), listeners_.end(),
                                       [t = token](const auto& entry) { return entry.first == t; });
        if (alive) listener(change);
    }
}

void AppCore::refreshMode() {
    if (recorder_) state_.recorder = recorder_->status();
    const RecorderStatus& r = state_.recorder;
    state_.attention.clear();
    switch (r.state) {
    case SessionState::Idle: state_.mode = PanelMode::Ready; break;
    case SessionState::Countdown:
    case SessionState::Starting: state_.mode = PanelMode::Countdown; break;
    case SessionState::Recording: state_.mode = PanelMode::Recording; break;
    case SessionState::Paused: {
        const bool minimized = r.sourceMinimized && r.resumeBlocker == RejectReason::SourceNotReady;
        state_.attention = pauseText(minimized ? PauseReason::SourceMinimized : r.pause, r.resumeBlocker);
        const bool editing = r.pause == PauseReason::MaskEdit && !minimized;
        state_.mode = state_.attention.empty() || editing ? PanelMode::Paused : PanelMode::Attention;
        break;
    }
    case SessionState::Saving: state_.mode = PanelMode::Saving; break;
    }
    if (active()) {
        state_.microphone = r.microphone;
        state_.speaker = r.speaker;
        state_.maskCount = r.maskCount;
    } else {
        state_.maskCount = masks_.masks.size();
    }
    recordingFlag_.set(active());
    if (tick_) {
        if (active() && !tick_.IsRunning()) tick_.Start();
        if (!active() && tick_.IsRunning()) tick_.Stop();
    }
    refreshTray();
}

void AppCore::refreshAppearance() {
    const bool dark = settings_.general.theme == ThemeChoice::System ? appsUseDarkTheme()
                                                                     : settings_.general.theme == ThemeChoice::Dark;
    const bool contrast = highContrastOn();
    const bool reduced = settings_.reducedMotion < 0 ? animationsDisabled() : settings_.reducedMotion == 1;
    if (tray_) tray_->themeChanged();
    const bool touch = tabletMode();
    if (dark == state_.darkTheme && contrast == state_.highContrast && reduced == state_.reducedMotion &&
        touch == state_.touch)
        return;
    const bool motion = reduced != state_.reducedMotion;
    state_.darkTheme = dark;
    state_.highContrast = contrast;
    state_.reducedMotion = reduced;
    state_.touch = touch;
    if (motion && recorder_) recorder_->setPointer(settings_.pointer, reduced);
    notify(AppChange::Theme);
}

void AppCore::refreshTray() {
    if (!tray_) return;
    const std::wstring time = durationText(state_.recorder.duration);
    switch (state_.mode) {
    case PanelMode::Ready: tray_->update(TrayIconState::Ready, L"Штрихкадр · Готов к записи"); break;
    case PanelMode::Countdown: tray_->update(TrayIconState::Ready, L"Штрихкадр · Отсчёт"); break;
    case PanelMode::Recording: tray_->update(TrayIconState::Recording, L"Штрихкадр · Запись " + time); break;
    case PanelMode::Paused: tray_->update(TrayIconState::Paused, L"Штрихкадр · Пауза " + time); break;
    case PanelMode::Attention: tray_->update(TrayIconState::Attention, L"Штрихкадр · " + state_.attention); break;
    case PanelMode::Saving: tray_->update(TrayIconState::Saving, L"Штрихкадр · Сохраняем"); break;
    }
}

void AppCore::showTrayMenu(POINT at) {
    std::vector<TrayMenuItem> items;
    const auto add = [&](Command command, bool isDefault = false) {
        items.push_back({std::wstring(describe(command, state_).title), [this, command] { execute(command); },
                         canExecute(command), isDefault});
    };
    add(Command::TogglePanel, true);
    items.push_back({});
    if (state_.mode == PanelMode::Ready) {
        add(Command::StartRecording);
    } else if (state_.mode == PanelMode::Countdown) {
        add(Command::CancelCountdown);
    } else {
        add(Command::TogglePause);
        add(Command::StopRecording);
    }
    add(Command::ShotDefault);
    items.push_back({});
    add(Command::OpenHistory);
    add(Command::OpenSettings);
    add(Command::Exit);
    tray_->showMenu(items, at);
}

void AppCore::onHotkey(int index) {
    static constexpr Command kCommands[kHotkeyCount] = {
        Command::TogglePanel, Command::StartRecording, Command::TogglePause, Command::StopRecording,
        Command::ShotDefault, Command::ShotRegion, Command::ToggleDrawing, Command::ToggleMicrophone,
    };
    if (index >= 0 && index < static_cast<int>(kHotkeyCount)) execute(kCommands[index]);
}

// Блокировка и сон одинаково убирают предпросмотры. Окна возвращаются, когда закончилось и то и другое.
void AppCore::setAway(bool& reason, bool on) {
    reason = on;
    if (on) {
        ++startEpoch_;
        frameOpen_ = false;  // кадр, который ещё снимается, показывать уже некому
        setDrawing(false);
        ink_->hideAll();
    }
    const bool away = locked_ || asleep_;
    if (!away) ink_->restore();  // рисунки остались в ролике: автор должен видеть то же, что зритель
    windows_->setAway(away);
}

void AppCore::onDisplayChanged() {
    refreshSource();
    notify(AppChange::Display | AppChange::Source);
}

void AppCore::updateSettings(const std::function<void(Settings&)>& change) {
    Settings next = settings_;
    change(next);
    normalize(next);
    if (next == settings_) return;
    const Settings previous = std::exchange(settings_, std::move(next));
    AppChange changed = AppChange::Settings;
    if (previous.hotkeys != settings_.hotkeys && hotkeys_) hotkeys_->apply(settings_.hotkeys);
    if (previous.pointer != settings_.pointer && recorder_) recorder_->setPointer(settings_.pointer, state_.reducedMotion);
    if (previous.general.alwaysOnTop != settings_.general.alwaysOnTop) {
        state_.pinned = settings_.general.alwaysOnTop;
        changed = changed | AppChange::Panel;
    }
    if (previous.video.size != settings_.video.size) {
        refreshSource();
        changed = changed | AppChange::Source;
    }
    scheduleSave();
    if (previous.general.theme != settings_.general.theme || previous.reducedMotion != settings_.reducedMotion)
        refreshAppearance();
    notify(changed);
}

void AppCore::resetHotkeys() {
    updateSettings([](Settings& s) { s.hotkeys = defaultHotkeys(); });
}

void AppCore::suspendHotkeys(bool suspended) {
    if (hotkeys_) hotkeys_->suspend(suspended);
    if (!suspended) notify(AppChange::Settings);
}

void AppCore::scheduleSave() {
    if (!saveTimer_) return;
    saveTimer_.Stop();
    saveTimer_.Start();
}

void AppCore::flush() {
    if (const Error error = storeSettings(settings_)) journalError("settings.store", error);
    if (const Error error = storeHistory(history_)) journalError("history.store", error);
}

HWND AppCore::owner() const {
    const HWND panel = windows_ ? windows_->panelHandle() : nullptr;
    return panel && IsWindowVisible(panel) ? panel : events_ ? events_->hwnd() : nullptr;
}

void AppCore::background(std::function<void()> work, std::function<void()> done) {
    if (!viewWork_) return;
    viewWork_->post([this, work = std::move(work), done = std::move(done)] {
        work();
        if (done) post(done);
    });
}

void AppCore::backgroundFiles(std::function<void()> work, std::function<void()> done) {
    if (!diskWork_) return;
    diskWork_->post([this, work = std::move(work), done = std::move(done)] {
        work();
        if (done) post(done);
    });
}

void AppCore::post(std::function<void()> action) {
    queue_.TryEnqueue([this, action = std::move(action)] {
        if (!stopped_) action();
    });
}

}  // namespace sk
