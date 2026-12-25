// Открытие и закрытие устройств звука по состоянию каналов. Всё выполняется в потоке control.
#include "../platform/clock.h"
#include "../platform/journal.h"
#include "recorder_impl.h"
#include "support.h"

namespace sk::record {

void journalAudio(std::size_t index, const char* what, std::optional<Ticks> elapsed) {
    std::string detail = index == kSpeaker ? "speaker " : "microphone ";
    detail += what;
    if (elapsed) detail += " ms=" + std::to_string(*elapsed / kTicksPerMs);
    journal("record.audio", detail);
}

void RecorderImpl::syncAudio(std::uint64_t serial) {
    Session* s = current(serial);
    if (!s || !s->source) return;
    for (std::size_t i = 0; i < kChannelCount; ++i) {
        bool want = false;
        std::string device;
        std::uint32_t revision = 0;
        Ticks commanded = 0;
        std::shared_ptr<AudioLane> lane;
        {
            const std::lock_guard lock(mutex_);
            const Channel& c = channels_[i];
            const SessionState state = machine_.state();
            // На паузе устройства остановлены; при запуске открываются заранее, до первого кадра.
            want = c.on && !c.failed && (state == SessionState::Starting || state == SessionState::Recording);
            device = c.pinned.empty() ? c.requested : c.pinned;
            revision = c.revision;
            commanded = c.commanded;
            lane = c.lane;
        }
        auto& capture = s->captures[i];
        if (capture && (!want || s->revisions[i] != revision)) {
            capture.reset();
            s->captureIds[i] = 0;  // запоздавший отказ закрытого устройства не должен помечать канал
            s->awaitingFirst[i] = false;
        }
        if (!want || capture || !lane) continue;

        // До открытия: смена устройства, пока оно открывается, тоже будет замечена.
        if (i == kSpeaker && !s->devices) {
            s->devices = AudioDeviceWatcher::create(
                [this, serial] { post([this, serial] { followDefaultOutput(serial); }); });
        }
        lane->awaitBlock();
        const std::uint64_t id = ++captureSerial_;
        s->captureIds[i] = id;
        const Error error = guarded(ErrorCode::AudioFailed, [&]() -> Error {
            auto failed = [this, serial, i, id](Error cause) {
                post([this, serial, i, id, cause] {
                    Session* live = current(serial);
                    if (!live || live->captureIds[i] != id) return;
                    live->captures[i].reset();
                    // Колонки по умолчанию отключили, а Windows уже выбрала другие: переход без отказа канала.
                    if (i == kSpeaker && cause.code == ErrorCode::AudioDeviceLost && moveToDefault(i)) {
                        return syncAudio(serial);
                    }
                    channelFailed(i, cause);
                });
            };
            auto started = AudioCapture::start(i == kSpeaker ? AudioFlow::Output : AudioFlow::Input, device, lane,
                                               std::move(failed));
            if (!started) return started.error();
            const std::string actual = started.value()->deviceId();
            capture = std::move(started).value();
            s->revisions[i] = revision;
            s->awaitingFirst[i] = true;
            journalAudio(i, "opened", now() - commanded);
            const std::lock_guard lock(mutex_);
            // Устройство фиксируется: после паузы откроется то же. Сбрасывают это явное включение, выбор
            // устройства и смена колонок по умолчанию.
            if (channels_[i].revision == revision) channels_[i].pinned = actual;
            return {};
        });
        if (error) channelFailed(i, error);
    }
}

// Смотрим только вывод: на другой микрофон без выбора пользователя запись не переходит (PRODUCT.md, раздел 5).
void RecorderImpl::followDefaultOutput(std::uint64_t serial) {
    if (current(serial) && moveToDefault(kSpeaker)) syncAudio(serial);
}

// Прежнее устройство по умолчанию остаётся рабочим и молчит, поэтому само оно о смене не скажет.
// Выбранное пользователем в настройках не заменяется.
bool RecorderImpl::moveToDefault(std::size_t index) {
    std::string pinned;
    {
        const std::lock_guard lock(mutex_);
        const Channel& c = channels_[index];
        if (!c.on || !c.requested.empty()) return false;
        pinned = c.pinned;
    }
    if (pinned.empty()) return false;
    const std::string preferred = defaultAudioDevice(index == kSpeaker ? AudioFlow::Output : AudioFlow::Input);
    if (preferred.empty() || preferred == pinned) return false;
    const std::lock_guard lock(mutex_);
    Channel& c = channels_[index];
    if (!c.on || !c.requested.empty() || c.pinned != pinned) return false;  // пока спрашивали, выбрали другое
    c.pinned.clear();
    ++c.revision;
    c.failed = false;
    c.commanded = now();
    journalAudio(index, "default");
    postChangedLocked();
    return true;
}

void RecorderImpl::noteFirstBlocks(Session& s) {
    for (std::size_t i = 0; i < kChannelCount; ++i) {
        if (!s.awaitingFirst[i]) continue;
        const std::lock_guard lock(mutex_);
        const Channel& c = channels_[i];
        const Ticks first = c.lane ? c.lane->firstBlock() : 0;
        if (first == 0) continue;
        s.awaitingFirst[i] = false;
        journalAudio(i, "first", first - c.commanded);
    }
}

void RecorderImpl::channelFailed(std::size_t index, const Error& error) {
    const bool lost = error.code == ErrorCode::AudioDeviceLost || error.code == ErrorCode::AudioDeviceMissing;
    NoticeKind kind = NoticeKind::SpeakerFailed;
    if (index == kMicrophone) {
        if (error.code == ErrorCode::AudioAccessDenied) kind = NoticeKind::MicrophoneDenied;
        else kind = lost ? NoticeKind::MicrophoneLost : NoticeKind::MicrophoneFailed;
    } else if (lost) {
        kind = NoticeKind::SpeakerLost;
    }
    journalError(index == kMicrophone ? "record.microphone" : "record.speaker", error);
    {
        const std::lock_guard lock(mutex_);
        channels_[index].failed = true;
        postChangedLocked();
    }
    emitNotice({kind, 0});
}

}  // namespace sk::record
