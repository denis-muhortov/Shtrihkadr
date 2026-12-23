#include "app_core.h"

#include <shellapi.h>

#include "../../core/base/text.h"
#include "../../engine/platform/journal.h"
#include "../../engine/platform/shell.h"
#include "messages.h"

namespace sk {
namespace {

constexpr int kNoticeMs = 6000;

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
    if (maskEditing_) {
        finishMasksFirst();
        return;
    }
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
    if (changed) {
        setDrawing(false);
        const bool uncovered = masks_.active();
        masks_ = {};  // маски закреплены за местом в прежнем кадре
        ink_->setTarget(target);
        inkShapes_.reset();
        if (recorder_) recorder_->setInk(nullptr);
        syncShotContext();
        refreshMode();
        windows_->closeCard("source");
        windows_->closeCard("masks");
        if (uncovered) {
            CardContent card;
            card.kind = CardKind::Attention;
            card.tag = "masks";
            card.title = L"Маски сняты";
            card.text = L"Они относились к прежнему источнику. В новом ничего не скрыто.";
            card.actions.push_back({L"Скрыть участок", Icon::Shield, [this] { editMasks(); }, true});
            card.actions.push_back({L"Понятно", Icon::Check, {}});
            windows_->showCard(std::move(card));
        }
        noticeWindowAudio();
    }
    notify(AppChange::Source | AppChange::Masks | AppChange::Drawing);
}

void AppCore::refreshSource() {
    if (state_.source) state_.source = describeSource(state_.source->target);
}

std::wstring AppCore::currentShotBlocker() {
    refreshSource();
    if (!state_.source) return L"источник не выбран";
    if (state_.source->status == TargetStatus::Ready) return {};
    const bool window = state_.source->target.kind == TargetKind::Window;
    if (state_.source->status == TargetStatus::Minimized) return L"окно свёрнуто";
    return window ? L"окно закрыто" : L"экран отключён";
}

void AppCore::restoreSource() {
    if (!state_.source || state_.source->target.kind != TargetKind::Window) return;
    const HWND window = state_.source->target.window;
    // Зависшее окно не должно остановить панель, поэтому команда только ставится ему в очередь.
    ShowWindowAsync(window, SW_RESTORE);
    SetForegroundWindow(window);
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
    case NoticeKind::MicrophoneDenied:  // другой микрофон не поможет: запрет действует на все
        card.tag = "microphone";
        card.title = L"Микрофон закрыт для программ";
        card.text = L"Видео продолжает записываться. Разрешите классическим приложениям доступ к микрофону "
                    L"в параметрах Windows, затем включите его на панели.";
        card.actions.push_back({L"Разрешить в Windows", Icon::ExternalLink, [this] {
                                    setMicrophone(false);  // иначе первое нажатие на панели выключило бы его
                                    openSettingsUri(L"ms-settings:privacy-microphone");
                                }, true, true});
        card.actions.push_back({L"Продолжить без микрофона", Icon::MicrophoneOff, [this] { setMicrophone(false); }});
        break;
    case NoticeKind::MicrophoneLost:
    case NoticeKind::MicrophoneFailed:
        card.tag = "microphone";
        card.title = notice.kind == NoticeKind::MicrophoneLost ? L"Микрофон отключён" : L"Микрофон не отвечает";
        card.text = L"Видео продолжает записываться.";
        card.actions.push_back({L"Выбрать микрофон", Icon::Microphone,
                                [this] { execute(Command::OpenAudioSettings); }, true});
        card.actions.push_back({L"Оставить без голоса", Icon::MicrophoneOff, [this] { setMicrophone(false); }});
        break;
    case NoticeKind::SpeakerLost:
    case NoticeKind::SpeakerFailed:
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
        return;  // скорость проверена до старта, посреди записи отвлекать незачем
    }
    windows_->showCard(std::move(card));
}

void AppCore::onAborted(Error error) {
    refreshMode();
    notify(AppChange::Mode | AppChange::Audio);
    if (quitting_) {
        leave();
        return;
    }
    if (std::exchange(restart_, false) && error.code == ErrorCode::Cancelled) {
        startRecording(launched_);
        return;
    }
    if (error && error.code != ErrorCode::Cancelled) startFailed(error);
}

void AppCore::onFinished(RecordResult result) {
    refreshMode();
    setDrawing(false);
    ink_->clear();  // пояснения относились к законченному ролику
    windows_->settleMaskEditor();
    windows_->closeFrameCheck();
    for (const char* tag : {"disk", "microphone", "speaker", "pause", "exit", "frames"}) windows_->closeCard(tag);
    if (!settings_.audio.rememberMicrophone) state_.microphone = false;
    refreshSource();
    if (!result.error) rememberVideo(result);
    notify(AppChange::Mode | AppChange::Audio | AppChange::Source | AppChange::Masks);
    if (quitting_ && complete(result)) leave();
    else showResult(result, std::exchange(quitting_, false));
}

bool AppCore::complete(const RecordResult& result) {
    return !result.error && !(result.partial && !result.fragments.empty());
}

void AppCore::showResult(const RecordResult& result, bool leaving) {
    CardContent card = result.error ? unassembledCard(result) : savedCard(result);
    if (leaving && !complete(result)) {
        windows_->closeCard("exit");
        execute(Command::ShowPanel);
        if (card.actions.size() > 3) card.actions.erase(card.actions.begin() + 1);  // в карточке до четырёх действий
        card.actions.push_back({L"Всё равно выйти", Icon::Exit, [this] { execute(Command::Exit); }});
    }
    windows_->showCard(std::move(card));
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

CardAction AppCore::openFragments(const std::filesystem::path& fragments) {
    return {L"Открыть папку", Icon::FolderOpen, [this, fragments] {
                fileWork_->post([this, fragments] {
                    if (const Error error = openFolder(fragments)) post([this, error] { failFile(error); });
                });
            }, false, true};
}

CardContent AppCore::unassembledCard(const RecordResult& result) {
    CardContent card;
    card.kind = CardKind::Error;
    card.tag = "error";
    // О нехватке места скажет сама ошибка.
    std::wstring why = result.reason == StopReason::DiskLow ? std::wstring{} : stopReasonText(result.reason);
    if (const auto end = why.find(L". "); end != std::wstring::npos) why.resize(end);  // дальше о том, что сохранено
    if (!why.empty()) why += L". ";
    why += errorText(result.error) + L".";
    if (result.savedFragments == 0) {
        // Собирать не из чего: «Повторить» закончилось бы тем же.
        card.title = L"Не удалось сохранить запись";
        card.text = why + L"\n\nГотовых фрагментов не осталось.";
        card.actions.push_back(folderAction(L"Выбрать другую папку", MediaKind::Video, card.tag, [] {}));
        card.actions.push_back({L"Закрыть", Icon::Close, {}});
        return card;
    }
    card.title = L"Не удалось собрать ролик";
    card.text = L"Фрагменты сохранены: " + durationText(result.savedDuration) + L" записи. " + why + L"\n\n" +
                result.fragments.wstring();
    const auto fragments = result.fragments;
    const auto target = folder(MediaKind::Video);
    card.actions.push_back({L"Повторить", Icon::Refresh,
                            [this, fragments, target] { retryFragments(fragments, target); }, true});
    card.actions.push_back(folderAction(L"Выбрать другую папку", MediaKind::Video, card.tag, [this, fragments] {
        retryFragments(fragments, folder(MediaKind::Video));
    }));
    card.actions.push_back(openFragments(fragments));
    return card;
}

CardContent AppCore::savedCard(const RecordResult& result) {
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
    return card;
}

}  // namespace sk
