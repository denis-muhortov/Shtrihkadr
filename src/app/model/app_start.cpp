#include "../../engine/platform/shell.h"
#include "../shell/capture_guard.h"
#include "app_core.h"
#include "messages.h"

namespace sk {
namespace {

std::filesystem::path sessionsFolder() { return appDataFolder() / L"sessions"; }

// Проверено ли именно то, что сейчас выбрано. Громкость и вид указателя на проверку не влияют.
bool sameStart(const RecordRequest& a, const RecordRequest& b) {
    return a.target == b.target && a.masks == b.masks && a.folder == b.folder && a.video == b.video &&
           a.audio.speaker == b.audio.speaker && a.audio.microphone == b.audio.microphone &&
           a.audio.outputDevice == b.audio.outputDevice && a.audio.inputDevice == b.audio.inputDevice;
}

}  // namespace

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
                                    // Таймер держит поле: обработчик, захвативший сам таймер, не дал бы его освободить.
                                    if (restoreTimer_) restoreTimer_.Stop();
                                    restoreTimer_ = queue_.CreateTimer();
                                    restoreTimer_.Interval(std::chrono::milliseconds(500));
                                    restoreTimer_.IsRepeating(false);
                                    restoreTimer_.Tick([retry](auto&&, auto&&) { retry(); });
                                    restoreTimer_.Start();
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

void AppCore::askMasksAgain() {
    CardContent card;
    card.kind = CardKind::Attention;
    card.tag = "masks";
    card.title = L"Проверьте скрытые участки";
    card.text = L"Источник изменил размер после настройки масок.";
    card.actions.push_back({L"Проверить маски", Icon::Shield, [this] { editMasks(); }, true});
    card.actions.push_back({L"Отмена", Icon::Close, {}});
    windows_->showCard(std::move(card));
}

// Запрос всегда строится из текущего состояния. Карточка с вопросом может висеть долго: за это время
// меняются источник, маски и звук, поэтому её кнопки заново проходят весь путь, а не помнят прежний запрос.
void AppCore::startRecording(Consent consent) {
    if (!canExecute(Command::StartRecording)) return;
    if (maskEditing_) {
        finishMasksFirst();
        return;
    }
    const Action retry = [this, consent] { startRecording(consent); };
    if (!sourceReady(retry)) return;
    if (!masksMatchSource()) {
        askMasksAgain();
        return;
    }
    if (cloudNotice({MediaKind::Video, "folder-video", retry, {}, {}})) return;
    if (!CaptureGuard::verify() && state_.panelVisible) {
        CardContent card;
        card.kind = CardKind::Attention;
        card.tag = "guard";
        card.title = L"Панель может попасть в ролик";
        card.text = L"Windows не исключила её из захвата. Скройте панель и управляйте записью клавишами или из трея.";
        card.actions.push_back({L"Скрыть и начать", Icon::EyeOff, [this, consent] {
                                    execute(Command::HidePanel);
                                    startRecording(consent);
                                }, true});
        card.actions.push_back({L"Отмена", Icon::Close, {}});
        windows_->showCard(std::move(card));
        return;
    }
    // Размер окна с масками виден только по настоящему кадру, поэтому такая проверка обязательна.
    const bool windowMasks = masks_.active() && state_.source->target.kind == TargetKind::Window;
    // 60 кадров/с и исходный размер доступны только после замера. Повторный старт берёт его из памяти.
    const bool heavy = settings_.video.fps > 30 || settings_.video.size == SizeProfile::Source;
    if (!settings_.video.checkBeforeStart && !windowMasks && !heavy) {
        launch(consent);
        return;
    }
    state_.preparing = true;
    notify(AppChange::Mode);
    longWork_->post([this, request = makeRequest(), consent, epoch = startEpoch_] {
        const auto ready = recorder_->check(request);
        post([this, request, ready, consent, epoch] {
            if (epoch == startEpoch_) onChecked(request, ready, consent);
            else startInterrupted();
        });
    });
}

// Рекордер в ожидании о блокировке не помнит: без этого запись пошла бы за закрытым экраном.
void AppCore::startInterrupted() {
    state_.preparing = false;
    notify(AppChange::Mode);
    CardContent card;
    card.kind = CardKind::Attention;
    card.tag = "error";
    card.title = L"Запись не началась";
    card.text = L"Во время проверки Windows заблокировали или компьютер ушёл в сон.";
    card.actions.push_back({L"Начать запись", Icon::Record, [this] { startRecording(); }, true});
    card.actions.push_back({L"Закрыть", Icon::Close, {}});
    windows_->showCard(std::move(card));
}

void AppCore::onChecked(const RecordRequest& checked, const Recorder::Readiness& ready, Consent consent) {
    state_.preparing = false;
    notify(AppChange::Mode);
    if (active() || !state_.source) return;
    if (!sameStart(checked, makeRequest())) {
        startRecording(consent);
        return;
    }
    if (ready.error) {
        startFailed(ready.error);
        return;
    }
    if (ready.microphone && checked.audio.microphone) {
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
        card.actions.push_back({L"Продолжить без микрофона", Icon::MicrophoneOff, [this, consent] {
                                    setMicrophone(false);
                                    startRecording(consent);
                                }});
        windows_->showCard(std::move(card));
        return;
    }
    if (ready.speaker && checked.audio.speaker) {
        CardContent card;
        card.kind = CardKind::Attention;
        card.tag = "speaker";
        card.title = L"Звук компьютера недоступен";
        card.text = errorText(ready.speaker);
        card.actions.push_back({L"Выбрать устройство", Icon::Speaker,
                                [this] { execute(Command::OpenAudioSettings); }, true});
        card.actions.push_back({L"Продолжить без звука", Icon::SpeakerOff, [this, consent] {
                                    setSpeaker(false);
                                    startRecording(consent);
                                }});
        windows_->showCard(std::move(card));
        return;
    }
    if (ready.disk.state == DiskState::Low && !consent.lowDisk) {
        CardContent card;
        card.kind = CardKind::Attention;
        card.tag = "disk";
        card.title = L"На диске мало места";
        card.text = L"Хватит на " + minutesText(ready.disk.secondsLeft) + L" записи.";
        card.actions.push_back({L"Всё равно начать", Icon::Record, [this, consent] {
                                    startRecording({true, consent.heavyVideo});
                                }, true});
        card.actions.push_back(folderAction(L"Выбрать папку", MediaKind::Video, card.tag, [this] { startRecording(); }));
        windows_->showCard(std::move(card));
        return;
    }
    if (offerLighterVideo(ready, consent)) return;
    launch(consent);
}

// Кодировщик не успевает в реальном времени. Молчать нельзя: пропуски стали бы видны уже в ролике.
bool AppCore::offerLighterVideo(const Recorder::Readiness& ready, Consent consent) {
    if (ready.encoder.realtime || consent.heavyVideo) return false;
    const SizeI frame = ready.output.frame;
    const bool fast = settings_.video.fps > 30;
    const bool large = computeOutput(frame, SizeProfile::Fit1080).frame != frame;
    if (!fast && !large) return false;  // легче уже некуда, о пропусках скажет сама запись
    CardContent card;
    card.kind = CardKind::Attention;
    card.tag = "error";
    card.title = L"Компьютер может не успевать";
    card.text = L"Проверка показала, что кадр " + sizeText(frame) + L" и " + std::to_wstring(settings_.video.fps) +
                L" кадров/с для него тяжелы: часть кадров пропадёт.";
    const auto lighter = [this, consent](auto change) {
        return [this, consent, change] {
            updateSettings(change);
            startRecording(consent);
        };
    };
    if (fast)
        card.actions.push_back({L"Записать 30 кадров/с", Icon::Record,
                                lighter([](Settings& s) { s.video.fps = 30; }), true});
    if (large)
        card.actions.push_back({L"Уменьшить до 1920 × 1080", Icon::Video,
                                lighter([](Settings& s) { s.video.size = SizeProfile::Fit1080; }), !fast});
    card.actions.push_back({L"Всё равно начать", Icon::Check, [this, consent] {
                                startRecording({consent.lowDisk, true});
                            }});
    windows_->showCard(std::move(card));
    return true;
}

void AppCore::launch(Consent consent) {
    if (!recorder_ || active()) return;
    launched_ = consent;
    lowDiskShown_ = false;
    exitWhenDone_ = false;  // новая запись отменяет прежнее намерение выйти вместе с его карточкой
    syncShotContext();
    for (const char* tag : {"source", "saved", "error", "disk", "microphone", "speaker", "masks", "exit"})
        windows_->closeCard(tag);
    const Transition started = recorder_->start(makeRequest());
    if (!started.accepted) return;
    recorder_->setInk(inkShapes_);
    recorder_->setPointerSuppressed(state_.drawing || serviceDepth_ > 0);
    refreshMode();
    notify(AppChange::Mode | AppChange::Audio);
}

void AppCore::startFailed(const Error& error) {
    const Action retry = [this] { startRecording(); };
    if (error.code == ErrorCode::MaskGeometryChanged) {
        askMasksAgain();
        return;
    }
    if (error.code == ErrorCode::FolderUnavailable || error.code == ErrorCode::AccessDenied ||
        error.code == ErrorCode::FileFailed) {
        folderProblem({MediaKind::Video, "folder-video", retry, {}, {}}, error);
        return;
    }
    CardContent card;
    card.kind = CardKind::Error;
    card.tag = "error";
    card.title = L"Запись не началась";
    card.text = errorText(error);
    if (error.code == ErrorCode::DiskFull) {
        card.actions.push_back(folderAction(L"Выбрать папку", MediaKind::Video, card.tag, retry));
        card.actions.back().primary = true;
    } else if (error.code == ErrorCode::MediaMissing)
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

}  // namespace sk
