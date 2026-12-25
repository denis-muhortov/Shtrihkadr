#include "app_core.h"
#include "../../engine/platform/journal.h"
#include "../../engine/platform/shell.h"

namespace sk {

CommandInfo describe(Command command, const AppState& state) {
    const auto info = [&](Icon icon, std::wstring_view title, std::optional<HotkeyCommand> hotkey = std::nullopt) {
        return CommandInfo{command, icon, title, hotkey};
    };
    const bool paused = state.recorder.state == SessionState::Paused;
    const bool session = state.recorder.state != SessionState::Idle;
    const auto& pointer = app().settings().pointer;
    switch (command) {
    case Command::TogglePanel:
        return state.panelVisible && !state.compact
                   ? info(Icon::Compact, L"Свернуть панель", HotkeyCommand::TogglePanel)
                   : info(Icon::Eye, L"Показать панель", HotkeyCommand::TogglePanel);
    case Command::ShowPanel: return info(Icon::Eye, L"Показать панель", HotkeyCommand::TogglePanel);
    case Command::HidePanel: return info(Icon::Minimize, L"Убрать в трей");
    case Command::ToggleCompact:
        return state.compact ? info(Icon::Expand, L"Развернуть панель", HotkeyCommand::TogglePanel)
                             : info(Icon::Compact, L"Свернуть панель", HotkeyCommand::TogglePanel);
    case Command::TogglePin:
        return state.pinned ? info(Icon::PinOff, L"Открепить") : info(Icon::Pin, L"Закрепить поверх окон");
    case Command::ToggleFrame:
        return app().settings().general.sourceFrame ? info(Icon::Region, L"Не показывать рамку записи")
                                                    : info(Icon::Region, L"Показывать рамку записи");
    case Command::ChooseSource: return info(Icon::Monitor, L"Выбрать источник");
    case Command::StartRecording: return info(Icon::Record, L"Начать запись", HotkeyCommand::StartRecording);
    case Command::SkipCountdown: return info(Icon::Record, L"Начать сразу");
    case Command::RestartCountdown: return info(Icon::Restart, L"Начать отсчёт заново");
    case Command::CancelCountdown: return info(Icon::Close, L"Отменить запись");
    case Command::TogglePause:
        return paused ? info(Icon::Resume, L"Продолжить запись", HotkeyCommand::TogglePause)
                      : info(Icon::Pause, L"Пауза", HotkeyCommand::TogglePause);
    case Command::RestoreSource: return info(Icon::Expand, L"Развернуть окно");
    case Command::StopRecording: return info(Icon::Stop, L"Остановить и сохранить", HotkeyCommand::StopRecording);
    case Command::ToggleMicrophone:
        return state.microphone ? info(Icon::Microphone, L"Выключить микрофон", HotkeyCommand::ToggleMicrophone)
                                : info(Icon::MicrophoneOff, L"Включить микрофон", HotkeyCommand::ToggleMicrophone);
    case Command::ToggleSpeaker:
        return state.speaker ? info(Icon::Speaker, L"Выключить звук компьютера")
                             : info(Icon::SpeakerOff, L"Включить звук компьютера");
    case Command::ToggleDrawing:
        return state.drawing ? info(Icon::Cursor, L"Закончить рисование", HotkeyCommand::ToggleDrawing)
                             : info(Icon::Pen, L"Рисовать", HotkeyCommand::ToggleDrawing);
    case Command::EditMasks: return info(Icon::Shield, L"Скрыть участок");
    case Command::RemoveMasks: return info(Icon::Trash, L"Снять все маски");
    case Command::CheckFrame: return info(Icon::Eye, L"Проверить кадр");
    case Command::ToggleCursor:
        return pointer.showCursor ? info(Icon::Cursor, L"Не показывать курсор") : info(Icon::Cursor, L"Показывать курсор");
    case Command::ToggleHalo:
        return pointer.halo ? info(Icon::Halo, L"Убрать подсветку курсора") : info(Icon::Halo, L"Подсветить курсор");
    case Command::ToggleClicks:
        return pointer.clicks ? info(Icon::Click, L"Не показывать клики") : info(Icon::Click, L"Показывать клики мыши");
    case Command::ToggleShortcuts:
        return pointer.shortcuts ? info(Icon::Keyboard, L"Не показывать сочетания")
                                 : info(Icon::Keyboard, L"Показывать сочетания клавиш");
    case Command::ShotDefault: return info(Icon::Screenshot, L"Сделать снимок", HotkeyCommand::ShotCurrent);
    case Command::ShotCurrent:
        return session ? info(Icon::Snapshot, L"Снять текущий кадр", HotkeyCommand::ShotCurrent)
                       : info(Icon::Snapshot, L"Снять текущий кадр");
    case Command::ShotMonitor: return info(Icon::Monitor, L"Снять весь экран");
    case Command::ShotWindow: return info(Icon::Window, L"Снять окно");
    case Command::ShotLastRegion: return info(Icon::LastRegion, L"Последняя область");
    case Command::ShotRegion: return info(Icon::Region, L"Новая область", HotkeyCommand::ShotRegion);
    case Command::OpenHistory: return info(Icon::History, L"Последние файлы");
    case Command::OpenSettings: return info(Icon::Settings, L"Настройки");
    case Command::OpenAudioSettings: return info(Icon::Sliders, L"Настроить звук");
    case Command::OpenFolderSettings: return info(Icon::Folder, L"Куда сохранять");
    case Command::OpenHotkeySettings: return info(Icon::Hotkey, L"Сочетания клавиш");
    case Command::OpenHelp: return info(Icon::Help, L"Справка");
    case Command::OpenVideoFolder: return info(Icon::FileVideo, L"Папка с видео");
    case Command::OpenShotFolder: return info(Icon::FileImage, L"Папка со снимками");
    case Command::Exit: return info(Icon::Exit, L"Выйти");
    }
    return info(Icon::More, L"Действие");
}

bool AppCore::canExecute(Command command) const {
    const SessionState s = state_.recorder.state;
    const bool idle = s == SessionState::Idle;
    const bool running = s == SessionState::Recording || s == SessionState::Paused;
    switch (command) {
    case Command::ChooseSource: return idle && !state_.preparing;  // источник ролика фиксирован до остановки
    case Command::StartRecording: return idle && recorder_ && !state_.preparing;
    case Command::SkipCountdown: return s == SessionState::Countdown;
    case Command::RestartCountdown: return s == SessionState::Countdown;
    case Command::CancelCountdown: return s == SessionState::Countdown || s == SessionState::Starting;
    case Command::TogglePause:
        return s == SessionState::Recording ||
               (s == SessionState::Paused && state_.recorder.resumeBlocker == RejectReason::None);
    case Command::RestoreSource:
        // Пауза могла начаться раньше и по другой причине. За экраном блокировки разворачивать нечего.
        return s == SessionState::Paused && state_.recorder.sourceMinimized &&
               state_.recorder.resumeBlocker == RejectReason::SourceNotReady;
    case Command::StopRecording: return running;
    case Command::ToggleDrawing: return state_.source.has_value() && s != SessionState::Saving;
    case Command::EditMasks: return state_.source.has_value() && !state_.preparing && (idle || running);
    case Command::RemoveMasks: return state_.maskCount > 0 && !state_.preparing && (idle || running);
    case Command::CheckFrame: return running;
    case Command::ShotCurrent: return running || (idle && state_.source.has_value());
    case Command::ShotLastRegion: return lastShotRegion_.has_value();
    default: return true;
    }
}

void AppCore::execute(Command command) {
    if (stopped_ || !windows_) return;
    const auto pointer = [this](bool PointerSettings::*field) {
        updateSettings([field](Settings& s) { s.pointer.*field = !(s.pointer.*field); });
    };
    const auto openPlace = [this](MediaKind kind) {
        const auto path = folder(kind);
        fileWork_->post([this, path] {
            Error error = probeFolder(path);
            if (!error) error = openFolder(path);
            if (error) post([this, error] { failFile(error); });
        });
    };
    switch (command) {
    case Command::TogglePanel:
        if (!state_.panelVisible || state_.compact) {
            execute(Command::ShowPanel);
            return;
        }
        setCompact(true);
        windows_->leavePanel();
        return;
    case Command::ShowPanel:
        state_.panelVisible = true;
        setCompact(false);  // раньше показа: панель раскрывается из язычка, а не появляется сразу целиком
        revealPanel();
        showPanelCards();
        return;
    case Command::HidePanel:
        state_.panelVisible = false;
        windows_->hidePanel();
        notify(AppChange::Panel);
        return;
    case Command::ToggleCompact:
        setCompact(!state_.compact);
        return;
    case Command::TogglePin:
        updateSettings([](Settings& s) { s.general.alwaysOnTop = !s.general.alwaysOnTop; });
        return;
    case Command::ToggleFrame:
        updateSettings([](Settings& s) { s.general.sourceFrame = !s.general.sourceFrame; });
        return;
    case Command::ChooseSource:
        if (!canExecute(command)) return;
        if (maskEditing_) {
            finishMasksFirst();
            return;
        }
        refreshSource();
        windows_->showSourcePicker();
        return;
    case Command::StartRecording: startRecording(); return;
    case Command::SkipCountdown: if (recorder_) recorder_->skipCountdown(); return;
    case Command::RestartCountdown:
        if (!canExecute(command)) return;
        restart_ = true;
        recorder_->cancel();
        return;
    case Command::CancelCountdown: if (recorder_) recorder_->cancel(); return;
    case Command::TogglePause:
        if (state_.recorder.state == SessionState::Paused) resumeRecording();
        else if (recorder_) recorder_->pause();
        return;
    case Command::RestoreSource: restoreSource(); return;
    case Command::StopRecording:
        if (recorder_ && canExecute(command)) recorder_->stop();
        return;
    case Command::ToggleMicrophone: toggleMicrophone(); return;
    case Command::ToggleSpeaker: toggleSpeaker(); return;
    case Command::ToggleDrawing:
        if (state_.drawing) ink_->returnFocus();
        setDrawing(!state_.drawing);
        return;
    case Command::EditMasks: editMasks(); return;
    case Command::RemoveMasks: confirmRemoveMasks(); return;
    case Command::CheckFrame: checkFrame(true, true); return;
    case Command::ToggleCursor: pointer(&PointerSettings::showCursor); return;
    case Command::ToggleHalo: pointer(&PointerSettings::halo); return;
    case Command::ToggleClicks: pointer(&PointerSettings::clicks); return;
    case Command::ToggleShortcuts:
        pointer(&PointerSettings::shortcuts);
        if (settings_.pointer.shortcuts && settings_.pointer.allowedShortcuts.empty()) {
            CardContent card;
            card.kind = CardKind::Attention;
            card.tag = "shortcuts";
            card.title = L"Отметьте сочетания";
            card.text = L"В ролик попадут только выбранные. Пока не выбрано ни одного.";
            card.actions.push_back({L"Выбрать сочетания", Icon::Keyboard, [this] {
                                        windows_->showSettings(static_cast<int>(SettingsSection::Look));
                                    }, true});
            windows_->showCard(std::move(card));
        }
        return;
    case Command::ShotDefault: {
        if (active() && state_.mode != PanelMode::Countdown) {
            execute(Command::ShotCurrent);
            return;
        }
        static constexpr Command kActions[] = {Command::ShotRegion, Command::ShotCurrent, Command::ShotMonitor,
                                               Command::ShotWindow, Command::ShotLastRegion};
        const Command action = kActions[static_cast<std::size_t>(settings_.shots.idleAction)];
        // Основное действие камеры не должно упираться в отсутствие источника или прежней области.
        execute(canExecute(action) ? action : Command::ShotRegion);
        return;
    }
    case Command::ShotCurrent: if (roomForShot()) shotCurrent(); return;
    case Command::ShotMonitor: if (roomForShot()) shotMonitor(); return;
    case Command::ShotWindow: if (roomForShot()) shotWindow(); return;
    case Command::ShotLastRegion: if (roomForShot()) shotLastRegion(); return;
    case Command::ShotRegion: if (roomForShot()) shotRegion(); return;
    case Command::OpenHistory: windows_->showHistory(); return;
    case Command::OpenSettings: windows_->showSettings(static_cast<int>(SettingsSection::General)); return;
    case Command::OpenAudioSettings: windows_->showSettings(static_cast<int>(SettingsSection::Audio)); return;
    case Command::OpenFolderSettings: windows_->showSettings(static_cast<int>(SettingsSection::Storage)); return;
    case Command::OpenHotkeySettings: windows_->showSettings(static_cast<int>(SettingsSection::Keys)); return;
    case Command::OpenHelp: windows_->showHelp(); return;
    case Command::OpenVideoFolder: openPlace(MediaKind::Video); return;
    case Command::OpenShotFolder: openPlace(MediaKind::Shot); return;
    case Command::Exit: requestExit(); return;
    }
}

}  // namespace sk
