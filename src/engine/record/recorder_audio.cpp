// Открытие и закрытие устройств звука по состоянию каналов. Всё выполняется в потоке control.
#include "../platform/journal.h"
#include "recorder_impl.h"
#include "support.h"

namespace sk::record {

void RecorderImpl::syncAudio(std::uint64_t serial) {
    Session* s = current(serial);
    if (!s || !s->source) return;
    for (std::size_t i = 0; i < kChannelCount; ++i) {
        bool want = false;
        std::string device;
        std::uint32_t revision = 0;
        std::shared_ptr<AudioLane> lane;
        {
            const std::lock_guard lock(mutex_);
            const Channel& c = channels_[i];
            const SessionState state = machine_.state();
            // На паузе устройства остановлены; при запуске открываются заранее, до первого кадра.
            want = c.on && !c.failed && (state == SessionState::Starting || state == SessionState::Recording);
            device = c.pinned.empty() ? c.requested : c.pinned;
            revision = c.revision;
            lane = c.lane;
        }
        auto& capture = s->captures[i];
        if (capture && (!want || s->revisions[i] != revision)) capture.reset();
        if (!want || capture || !lane) continue;

        const std::uint64_t id = ++captureSerial_;
        s->captureIds[i] = id;
        const Error error = guarded(ErrorCode::AudioFailed, [&]() -> Error {
            auto failed = [this, serial, i, id](Error cause) {
                post([this, serial, i, id, cause] {
                    Session* live = current(serial);
                    if (!live || live->captureIds[i] != id) return;
                    live->captures[i].reset();
                    channelFailed(i, cause);
                });
            };
            auto started = AudioCapture::start(i == kSpeaker ? AudioFlow::Output : AudioFlow::Input, device, lane,
                                               std::move(failed));
            if (!started) return started.error();
            const std::string actual = started.value()->deviceId();
            capture = std::move(started).value();
            s->revisions[i] = revision;
            const std::lock_guard lock(mutex_);
            // Устройство фиксируется: после паузы откроется то же, а не новое по умолчанию.
            if (channels_[i].revision == revision) channels_[i].pinned = actual;
            return {};
        });
        if (error) channelFailed(i, error);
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
