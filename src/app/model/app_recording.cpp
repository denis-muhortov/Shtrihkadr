#include "app_core.h"

#include <shellapi.h>

#include "../../core/base/text.h"
#include "../../engine/platform/journal.h"
#include "../../engine/platform/shell.h"
#include "../shell/capture_guard.h"
#include "messages.h"

namespace sk {
namespace {

constexpr int kNoticeMs = 6000;

std::filesystem::path sessionsFolder() { return appDataFolder() / L"sessions"; }

}  // namespace

SourceView AppCore::describeSource(const CaptureTarget& target) const {
    SourceView view;
    view.target = target;
    const TargetState now = inspectTarget(target);
    view.status = now.status;
    switch (target.kind) {
    case TargetKind::Monitor:
    case TargetKind::Region: {
        const auto monitor = findMonitor(target.monitorDevice);
        const std::wstring number = L"Экран " + std::to_wstring(monitor ? monitor->number : 0);
        if (target.kind == TargetKind::Monitor) {
            view.icon = Icon::Monitor;
            view.title = monitor ? number : L"Экран отключён";
            if (monitor) view.details = sizeText(monitor->bounds.size()) + (monitor->primary ? L" · Основной" : L"");
        } else {
            view.icon = Icon::Region;
            view.title = L"Область";
            view.details = sizeText(target.region.size()) + (monitor ? L" · " + number : L"");
        }
        break;
    }
    case TargetKind::Window: {
        view.icon = Icon::Window;
        const auto window = describeWindow(target.window);
        view.title = window ? (window->title.empty() ? window->app : window->title) : L"Окно закрыто";
        if (window) view.details = window->app;
        if (now.status == TargetStatus::Ready) view.details += L" · " + sizeText(now.geometry.size);
        if (now.status == TargetStatus::Minimized) view.details += L" · Свёрнуто";
        break;
    }
    case TargetKind::None: break;
    }
    if (!now.geometry.size.empty())
        view.output = L"Видео " + sizeText(computeOutput(now.geometry.size, settings_.video.size).frame);
    return view;
}

void AppCore::selectSource(const CaptureTarget& target) {
    if (active() || state_.preparing) return;  // источник ролика фиксирован до остановки
    const SourceView view = describeSource(target);
    if (view.status == TargetStatus::Gone) {
        state_.source.reset();
        syncShotContext();
        CardContent card;
        card.kind = CardKind::Attention;
        card.tag = "source";
        card.title = L"Источник недоступен";
        card.text = L"Он закрылся, пока вы выбирали. Выберите другой.";
        card.actions.push_back({L"Выбрать источник", Icon::Monitor, [this] { execute(Command::ChooseSource); }, true});
        windows_->showCard(std::move(card));
        notify(AppChange::Source);
        return;
    }
    const bool changed = !state_.source || !(state_.source->target == target);
    state_.source = view;
    if (target.kind == TargetKind::Region) {
        const auto monitor = findMonitor(target.monitorDevice);
        if (monitor) lastVideoRegion_ = LastRegion{target.monitorDevice, target.region, monitor->bounds.size()};
    }
    if (changed) {
        setDrawing(false);
        masks_ = {};  // маски закреплены за местом в прежнем кадре
        ink_->setTarget(target);
        inkShapes_.reset();
        if (recorder_) recorder_->setInk(nullptr);
        syncShotContext();
        refreshMode();
        windows_->closeCard("source");
    }
    notify(AppChange::Source | AppChange::Masks | AppChange::Drawing);
}

void AppCore::refreshSource() {
    if (state_.source) state_.source = describeSource(state_.source->target);
}

bool AppCore::sourceReady(const Action& retry) {
    refreshSource();
    notify(AppChange::Source);
    if (!state_.source) {
        windows_->showSourcePicker();
        return false;
    }
    if (state_.source->status == TargetStatus::Ready) return true;
    CardContent card;
    card.kind = CardKind::Attention;
    card.tag = "source";
    if (state_.source->status == TargetStatus::Minimized) {
        const HWND window = state_.source->target.window;
        card.title = L"Окно свёрнуто";
        card.text = L"Разверните его, чтобы запись увидела содержимое.";
        card.actions.push_back({L"Развернуть", Icon::Expand, [this, window, retry] {
                                    ShowWindow(window, SW_RESTORE);
                                    // Окну нужно время на анимацию и первую отрисовку.
                                    const auto timer = queue_.CreateTimer();
                                    timer.Interval(std::chrono::milliseconds(500));
                                    timer.IsRepeating(false);
                                    timer.Tick([retry, timer](auto&&, auto&&) { retry(); });
                                    timer.Start();
                                }, true});
    } else {
        // Прежний объект исчез. Другой вместо него выбирает только пользователь.
        card.title = L"Источник недоступен";
        card.text = L"Окно закрыто или экран отключён. Выберите, что записать.";
    }
    card.actions.push_back({L"Выбрать другой", Icon::Monitor, [this] { execute(Command::ChooseSource); }});
    windows_->showCard(std::move(card));
    return false;
}

RecordRequest AppCore::makeRequest() const {
    RecordRequest request;
    request.target = state_.source->target;
    request.folder = folder(MediaKind::Video);
    request.sessions = sessionsFolder();
    request.video = settings_.video;
    request.audio = settings_.audio;
    request.audio.microphone = state_.microphone;
    request.audio.speaker = state_.speaker;
    request.pointer = settings_.pointer;
    request.reducedMotion = state_.reducedMotion;
    request.masks = masks_;
    return request;
}

void AppCore::startRecording() {
    if (!canExecute(Command::StartRecording)) return;
    const Action retry = [this] { startRecording(); };
    if (!sourceReady(retry)) return;
    if (!masksMatchSource()) {
        CardContent card;
        card.kind = CardKind::Attention;
        card.tag = "masks";
        card.title = L"Проверьте скрытые участки";
        card.text = L"Источник изменил размер после настройки масок.";
        card.actions.push_back({L"Проверить маски", Icon::Shield, [this] { editMasks(); }, true});
        card.actions.push_back({L"Отмена", Icon::Close, {}});
        windows_->showCard(std::move(card));
        return;
    }
    if (cloudNotice(MediaKind::Video, retry)) return;
    if (!CaptureGuard::verify() && state_.panelVisible) {
        CardContent card;
        card.kind = CardKind::Attention;
        card.tag = "guard";
        card.title = L"Панель может попасть в ролик";
        card.text = L"Windows не исключила её из захвата. Скройте панель и управляйте записью клавишами или из трея.";
        card.actions.push_back({L"Скрыть и начать", Icon::EyeOff, [this] {
                                    execute(Command::HidePanel);
                                    startRecording();
                                }, true});
        card.actions.push_back({L"Отмена", Icon::Close, {}});
        windows_->showCard(std::move(card));
        return;
    }
    RecordRequest request = makeRequest();
    if (!settings_.video.checkBeforeStart) {
        launch(std::move(request));
        return;
    }
    state_.preparing = true;
    notify(AppChange::Mode);
    longWork_->post([this, request = std::move(request)]() mutable {
        const auto ready = recorder_->check(request);
        auto shared = std::make_shared<RecordRequest>(std::move(request));
        post([this, shared, ready] { onChecked(std::move(*shared), ready); });
    });
}

void AppCore::onChecked(RecordRequest request, Recorder::Readiness ready) {
    state_.preparing = false;
    notify(AppChange::Mode);
    if (ready.error) {
        startFailed(ready.error);
        return;
    }
    auto shared = std::make_shared<RecordRequest>(std::move(request));
    if (ready.microphone && shared->audio.microphone) {
        const bool denied = ready.microphone.code == ErrorCode::AudioAccessDenied;
        CardContent card;
        card.kind = CardKind::Attention;
        card.tag = "microphone";
        card.title = denied ? L"Микрофон закрыт для программ" : L"Микрофон не отвечает";
        card.text = denied ? L"Разрешите классическим приложениям доступ к микрофону в параметрах Windows."
                           : errorText(ready.microphone);
        if (denied)
            card.actions.push_back({L"Разрешить в Windows", Icon::ExternalLink,
                                    [] { openSettingsUri(L"ms-settings:privacy-microphone"); }, true, true});
        else
            card.actions.push_back({L"Выбрать микрофон", Icon::Microphone,
                                    [this] { execute(Command::OpenAudioSettings); }, true});
        card.actions.push_back({L"Продолжить без микрофона", Icon::MicrophoneOff, [this, shared] {
                                    setMicrophone(false);
                                    shared->audio.microphone = false;
                                    launch(*shared);
                                }});
        windows_->showCard(std::move(card));
        return;
    }
    if (ready.speaker && shared->audio.speaker) {
        CardContent card;
        card.kind = CardKind::Attention;
        card.tag = "speaker";
        card.title = L"Звук компьютера недоступен";
        card.text = errorText(ready.speaker);
        card.actions.push_back({L"Выбрать устройство", Icon::Speaker,
                                [this] { execute(Command::OpenAudioSettings); }, true});
        card.actions.push_back({L"Продолжить без звука", Icon::SpeakerOff, [this, shared] {
                                    setSpeaker(false);
                                    shared->audio.speaker = false;
                                    launch(*shared);
                                }});
        windows_->showCard(std::move(card));
        return;
    }
    if (ready.disk.state == DiskState::Low) {
        CardContent card;
        card.kind = CardKind::Attention;
        card.tag = "disk";
        card.title = L"На диске мало места";
        card.text = L"Хватит на " + minutesText(ready.disk.secondsLeft) + L" записи.";
        card.actions.push_back({L"Всё равно начать", Icon::Record, [this, shared] { launch(*shared); }, true});
        card.actions.push_back({L"Выбрать папку", Icon::Folder, [this] {
                                    chooseFolder(MediaKind::Video, [this] { startRecording(); });
                                }});
        windows_->showCard(std::move(card));
        return;
    }
    launch(std::move(*shared));
}

void AppCore::launch(RecordRequest request) {
    if (!recorder_ || active()) return;
    lowDiskShown_ = false;
    syncShotContext();
    for (const char* tag : {"source", "saved", "error", "disk", "microphone", "speaker"}) windows_->closeCard(tag);
    const Transition started = recorder_->start(std::move(request));
    if (!started.accepted) return;
    recorder_->setInk(inkShapes_);
    recorder_->setPointerSuppressed(state_.drawing || serviceDepth_ > 0);
    refreshMode();
    notify(AppChange::Mode | AppChange::Audio);
}

void AppCore::startFailed(const Error& error) {
    const Action retry = [this] { startRecording(); };
    if (error.code == ErrorCode::FolderUnavailable || error.code == ErrorCode::AccessDenied ||
        error.code == ErrorCode::FileFailed) {
        folderProblem(MediaKind::Video, error, retry);
        return;
    }
    CardContent card;
    card.kind = CardKind::Error;
    card.tag = "error";
    card.title = L"Запись не началась";
    card.text = errorText(error);
    if (error.code == ErrorCode::DiskFull)
        card.actions.push_back({L"Выбрать папку", Icon::Folder,
                                [this, retry] { chooseFolder(MediaKind::Video, retry); }, true});
    else if (error.code == ErrorCode::MediaMissing)
        card.actions.push_back({L"Открыть компоненты", Icon::ExternalLink,
                                [] { openSettingsUri(L"ms-settings:optionalfeatures"); }, true, true});
    else if (error.code == ErrorCode::EncoderUnavailable || error.code == ErrorCode::EncoderFailed)
        card.actions.push_back({L"Параметры видео", Icon::Sliders, [this] {
                                    windows_->showSettings(static_cast<int>(SettingsSection::Recording));
                                }, true});
    else
        card.actions.push_back({L"Повторить", Icon::Refresh, retry, true});
    if (error.code == ErrorCode::SourceUnavailable || error.code == ErrorCode::CaptureDenied ||
        error.code == ErrorCode::CaptureFailed)
        card.actions.push_back({L"Выбрать другой источник", Icon::Monitor,
                                [this] { execute(Command::ChooseSource); }});
    windows_->showCard(std::move(card));
}

void AppCore::resumeRecording() {
    if (!recorder_) return;
    const Transition t = recorder_->resume();
    if (t.accepted) {
        windows_->closeCard("pause");
        return;
    }
    if (t.reject == RejectReason::MasksNotVerified) editMasks();
}

void AppCore::onNotice(Notice notice) {
    CardContent card;
    card.kind = CardKind::Attention;
    switch (notice.kind) {
    case NoticeKind::MicrophoneLost:
    case NoticeKind::MicrophoneDenied:
        card.tag = "microphone";
        card.title = notice.kind == NoticeKind::MicrophoneLost ? L"Микрофон отключён" : L"Микрофон закрыт для программ";
        card.text = L"Видео продолжает записываться.";
        card.actions.push_back({L"Выбрать микрофон", Icon::Microphone,
                                [this] { execute(Command::OpenAudioSettings); }, true});
        card.actions.push_back({L"Оставить без голоса", Icon::MicrophoneOff, [this] { setMicrophone(false); }});
        break;
    case NoticeKind::SpeakerLost:
    case NoticeKind::AudioFailed:
        card.tag = "speaker";
        card.title = L"Звук компьютера пропал";
        card.text = L"Видео продолжает записываться.";
        card.actions.push_back({L"Выбрать устройство", Icon::Speaker,
                                [this] { execute(Command::OpenAudioSettings); }, true});
        card.actions.push_back({L"Оставить без звука", Icon::SpeakerOff, [this] { setSpeaker(false); }});
        break;
    case NoticeKind::DiskLow:
        if (std::exchange(lowDiskShown_, true)) {
            windows_->closeCard("disk");  // обновить оценку, а не копить карточки
        }
        card.tag = "disk";
        card.title = L"На диске мало места";
        card.text = L"Осталось " + minutesText(notice.value) + L".";
        card.actions.push_back({L"Остановить и сохранить", Icon::Stop,
                                [this] { execute(Command::StopRecording); }, true});
        card.actions.push_back({L"Открыть папку", Icon::FolderOpen,
                                [this] { execute(Command::OpenVideoFolder); }, false, true});
        break;
    case NoticeKind::FramesDropped:
        card.tag = "frames";
        card.title = L"Компьютер не успевает";
        card.text = L"Часть кадров пропущена, звук не сбит. Для следующей записи выберите 30 кадров/с или меньший размер.";
        card.autoHideMs = kNoticeMs * 2;
        break;
    case NoticeKind::SoftwareEncoder:
        return;  // виден в настройках, посреди записи отвлекать незачем
    }
    windows_->showCard(std::move(card));
}

void AppCore::onAborted(Error error) {
    refreshMode();
    notify(AppChange::Mode | AppChange::Audio);
    if (quitting_) {
        quit();
        return;
    }
    if (std::exchange(restart_, false) && error.code == ErrorCode::Cancelled) {
        startRecording();
        return;
    }
    if (error && error.code != ErrorCode::Cancelled) startFailed(error);
}

void AppCore::onFinished(RecordResult result) {
    refreshMode();
    setDrawing(false);
    ink_->clear();  // пояснения относились к законченному ролику
    windows_->closeTransient();
    for (const char* tag : {"disk", "microphone", "speaker", "pause", "exit", "frames"}) windows_->closeCard(tag);
    if (!settings_.audio.rememberMicrophone) state_.microphone = false;
    refreshSource();
    if (!result.error) rememberVideo(result);
    notify(AppChange::Mode | AppChange::Audio | AppChange::Source | AppChange::Masks);
    if (quitting_) quit();
    else if (result.error) showUnsaved(result);
    else showSaved(result);
}

void AppCore::rememberVideo(const RecordResult& result) {
    HistoryItem item;
    item.kind = MediaKind::Video;
    item.path = pathToUtf8(result.file);
    item.createdUnix = unixNow();
    item.durationMs = result.duration / kTicksPerMs;
    item.width = result.frame.w;
    item.height = result.frame.h;
    item.bytes = result.bytes;
    remember(std::move(item));
}

void AppCore::showUnsaved(const RecordResult& result) {
    CardContent card;
    card.kind = CardKind::Error;
    card.tag = "error";
    card.title = L"Не удалось собрать ролик";
    card.text = L"Фрагменты сохранены. " + errorText(result.error) + L".";
    const auto fragments = result.fragments;
    const auto target = folder(MediaKind::Video);
    card.actions.push_back({L"Повторить", Icon::Refresh,
                            [this, fragments, target] { retryFragments(fragments, target); }, true});
    card.actions.push_back({L"Выбрать другую папку", Icon::Folder, [this, fragments] {
                                chooseFolder(MediaKind::Video, [this, fragments] {
                                    retryFragments(fragments, folder(MediaKind::Video));
                                });
                            }});
    windows_->showCard(std::move(card));
}

void AppCore::showSaved(const RecordResult& result) {
    CardContent card;
    card.kind = CardKind::Success;
    card.tag = "saved";
    card.title = L"Запись сохранена";
    card.text = result.file.filename().wstring() + L"\n" + durationText(result.duration) + L" · " +
                bytesText(result.bytes) + L" · " + sizeText(result.frame);
    std::wstring why = stopReasonText(result.reason);
    const bool unused = result.partial && !result.fragments.empty();
    if (unused) why = L"Вошла только часть записи. Остальные фрагменты сохранены, сборку можно повторить";
    else if (why.empty() && result.partial) why = L"Последние секунды восстановить не удалось";
    if (!why.empty()) {
        card.kind = CardKind::Attention;
        card.text += L"\n" + why + L".";
    }
    card.picture = result.cover;
    const std::string path = pathToUtf8(result.file);
    card.actions.push_back({L"Открыть", Icon::Play, [this, path] { openFile(path); }, true});
    card.actions.push_back({L"Скопировать файл", Icon::Copy, [this, path] { copyFile(path); }, false, true});
    card.actions.push_back({L"Показать в папке", Icon::FolderOpen, [this, path] { revealFile(path); }, false, true});
    if (unused) {
        card.actions.push_back({L"Собрать заново", Icon::Refresh, [this, fragments = result.fragments] {
                                    retryFragments(fragments, folder(MediaKind::Video));
                                }});
    }
    windows_->showCard(std::move(card));
}

}  // namespace sk
