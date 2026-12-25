// Жизнь конвейера в потоке control: открытие, первый кадр, пауза, продолжение, отмена и сохранение.
#include "../../core/base/text.h"
#include "../../core/files/naming.h"
#include "../encode/segments.h"
#include "../platform/clock.h"
#include "../platform/journal.h"
#include "encoder_choice.h"
#include "finalize.h"
#include "recorder_hooks.h"
#include "recorder_impl.h"
#include "support.h"

namespace sk::record {
namespace {

constexpr Ticks kOpenTimeout = 5 * kTicksPerSecond;
// Статичный экран кадров не присылает, и каждое лишнее ожидание отрезает время от ролика.
constexpr int kResumeWaitMs = 50;

}  // namespace

Session* RecorderImpl::current(std::uint64_t serial) {
    return session_ && session_->serial == serial ? session_.get() : nullptr;
}

void RecorderImpl::beginSession(std::uint64_t serial, const RecordRequest& request) {
    auto session = std::make_unique<Session>();
    session->serial = serial;
    session->request = request;
    session->nextSecond = now() + kTicksPerSecond;
    session_ = std::move(session);
}

void RecorderImpl::openPipeline(std::uint64_t serial) {
    Session* s = current(serial);
    if (!s || s->source) return;
    {
        const std::lock_guard lock(mutex_);
        if (serial != serial_ || machine_.state() != SessionState::Starting) return;
    }
    const Error error = guarded(ErrorCode::CaptureFailed, [&] { return openCapture(*s); });
    if (error) return abortStarting(serial, error);
    syncAudio(serial);
}

// Только память и устройства: до первого кадра на диске ничего не появляется.
Error RecorderImpl::openCapture(Session& s) {
    s.media = std::make_unique<MediaFoundationScope>();
    if (s.media->error()) return s.media->error();
    auto device = GraphicsDevice::create();
    if (!device) return device.error();
    s.device = std::move(device).value();
    auto source = FrameSource::open(s.device, s.request.target, sourceCallback(s.serial, ++s.sourceGeneration));
    if (!source) return source.error();
    s.source = std::shared_ptr<FrameSource>(std::move(source).value());
    {
        const std::lock_guard lock(mutex_);
        source_ = s.source;
        device_ = s.device;
    }
    openTracker(s.request.target);
    s.openDeadline = now() + kOpenTimeout;
    return {};
}

void RecorderImpl::pollFirstFrame(Session& s) {
    const std::uint64_t serial = s.serial;
    const Error error = guarded(ErrorCode::CaptureFailed, [&]() -> Error {
        const auto first = s.source->latest();
        if (!first) {
            const TargetStatus status = s.source->state().status;
            if (status == TargetStatus::Gone) return Error{ErrorCode::SourceUnavailable};
            if (status == TargetStatus::Minimized) return Error{ErrorCode::SourceMinimized};
            if (now() > s.openDeadline) return Error{ErrorCode::CaptureFailed};
            return {};
        }
        s.openDeadline = 0;
        return acceptFirstFrame(s, *first);
    });
    if (error) abortStarting(serial, error);
}

void RecorderImpl::abortStarting(std::uint64_t serial, const Error& cause) {
    journalError("record.start", cause);
    const std::lock_guard lock(mutex_);
    if (serial == serial_) applyLocked(machine_.cancel(), cause);
}

Error RecorderImpl::acceptFirstFrame(Session& s, const SourceFrame& first) {
    const VideoSettings& video = s.request.video;
    const OutputLayout layout = computeOutput(first.geometry.size, video.size);
    std::shared_ptr<const MaskSet> masks;
    std::array<std::shared_ptr<AudioLane>, kChannelCount> lanes;
    {
        const std::lock_guard lock(mutex_);
        masks = masks_;
        for (std::size_t i = 0; i < kChannelCount; ++i) lanes[i] = channels_[i].lane;
    }
    if (!framePermitted(*masks, first.geometry)) return Error{ErrorCode::MaskGeometryChanged};

    const EncodeProfile profile = encodeProfile(layout.frame, video);
    const auto forced = recorderHooks().encoder;
    EncoderCheck checked;
    if (!forced) {
        const auto result = cachedEncoderCheck(profile, std::nullopt);
        if (!result) return result.error();
        checked = result.value();
    }
    auto choice = chooseEncoder(profile, forced, checked);
    if (!choice) return choice.error();
    const EncoderKind kind = choice->encoder->kind();
    auto audio = AudioEncoder::create(profile.audioBitrate);
    if (!audio) return audio.error();
    auto compositor = Compositor::create(s.device);
    if (!compositor) return compositor.error();

    s.budget = diskBudget(profile);
    const auto free = diskFree(existingAncestor(s.request.folder));
    if (!free) return Error{ErrorCode::FolderUnavailable};
    const DiskForecast forecast = forecastDisk(*free, 0, s.budget);
    if (forecast.state == DiskState::Critical) return Error{ErrorCode::DiskFull};

    auto folder = SessionFolder::create(s.request.folder, s.request.sessions);
    if (!folder) return folder.error();
    s.folder = std::move(folder).value();
    RecoveryManifest manifest;
    manifest.sessionId = s.folder.id();
    manifest.outputName = toUtf8(defaultFileName(MediaKind::Video, localDateTime()));
    manifest.frame = layout.frame;
    manifest.fps = video.fps;
    auto writer = SegmentWriter::create(s.folder.path(), std::move(manifest), audio.value()->format());
    if (!writer) return writer.error();

    s.queue = std::make_unique<FrameQueue>();
    EncodeParts parts{std::move(choice.value().encoder), std::move(audio).value(), std::move(writer).value(), lanes,
                      video.fps};
    // Базы закрытые: преобразование делается здесь, а не внутри make_unique.
    EncodeHost& encodeHost = *this;
    VideoHost& videoHost = *this;
    s.encode = std::make_unique<EncodePipe>(encodeHost, *s.queue, std::move(parts));
    s.video = std::make_unique<VideoPipe>(videoHost, *s.queue, std::move(compositor).value(), layout,
                                          first.geometry.size, video.fps);
    // Кодировщики открывались долго: кадром 0 становится самый свежий.
    const SourceFrame frame = s.source->latest().value_or(first);
    const RectI desktop = s.source->state().desktop;
    {
        const std::lock_guard lock(mutex_);
        // Отменён, пока открывались: всё созданное уберёт discard.
        if (serial_ != s.serial || machine_.state() != SessionState::Starting) return {};
        if (!framePermitted(*masks_, frame.geometry)) return Error{ErrorCode::MaskGeometryChanged};
        timeline_.start(now());
        const Transition t = machine_.firstFrame();
        if (!t.accepted) return Error{ErrorCode::MaskGeometryChanged};
        ++run_;
        syncLanesLocked();
        layout_ = layout;
        sourceSize_ = frame.geometry.size;
        desktop_ = desktop;
        encoder_ = kind;
        disk_ = forecast;
        journal("record.state", "recording");
        journal("record.profile", std::to_string(layout.frame.w) + "x" + std::to_string(layout.frame.h) + " fps=" +
                                      std::to_string(video.fps));
    }
    // С этого места сеанс обязан дойти до finished.
    Error started = s.encode->start();
    if (!started) started = s.video->start(frame);
    if (started) {
        journalError("record.start", started);
        const std::lock_guard lock(mutex_);
        failLocked(StopReason::EncoderFailed, started);
        return {};
    }
    journal("record.encoder", choice->note);  // только после старта: проверка до записи сюда не попадает
    runTracker(true);
    {
        const std::lock_guard lock(mutex_);
        postChangedLocked();
    }
    if (kind == EncoderKind::Software && !forced) emitNotice({NoticeKind::SoftwareEncoder, 0});
    return {};
}

void RecorderImpl::suspendMedia(std::uint64_t serial) {
    Session* s = current(serial);
    if (!s) return;
    syncAudio(serial);
    runTracker(false);
}

void RecorderImpl::resumeMedia(std::uint64_t serial, std::uint64_t run) {
    Session* s = current(serial);
    if (!s || !s->source) return;
    {
        const std::lock_guard lock(mutex_);
        if (run != run_ || machine_.state() != SessionState::Recording) return;
    }
    const Ticks requested = now();
    syncAudio(serial);
    const auto frame = s->source->waitFresh(requested, kResumeWaitMs);
    // «Источник недоступен» при живом окне или мониторе (область за экраном) — сбой захвата, а не отключение.
    const CaptureTarget& target = s->request.target;
    const bool removed = !frame && frame.error().code == ErrorCode::SourceUnavailable &&
                         (target.kind == TargetKind::Window ? inspectTarget(target).status == TargetStatus::Gone
                                                            : !targetMonitor(target));
    if (!frame && !removed && frame.error().code != ErrorCode::SourceMinimized) {
        sourceStalled(*s, frame.error());
        return;
    }
    {
        const std::lock_guard lock(mutex_);
        if (run != run_) return;
        if (!frame) {
            if (frame.error().code == ErrorCode::SourceMinimized) {
                s->minimized = true;
                applyLocked(machine_.interrupt(PauseReason::SourceMinimized), frame.error());
            } else {
                failLocked(target_.kind == TargetKind::Window ? StopReason::SourceClosed
                                                              : StopReason::DisplayRemoved,
                           frame.error());
            }
            return;
        }
        if (!framePermitted(*masks_, frame->geometry)) {
            geometryFlagged_ = true;
            applyLocked(machine_.interrupt(PauseReason::GeometryChanged), {ErrorCode::MaskGeometryChanged});
            return;
        }
        timeline_.resume(now());
        syncLanesLocked();
        postChangedLocked();
    }
    runTracker(true);
    if (s->video) s->video->wake();
}

void RecorderImpl::stopCapture(Session& s) {
    s.openDeadline = 0;
    closeTracker();
    s.devices.reset();
    for (auto& capture : s.captures) capture.reset();
    // Остановка источника вне mutex_: она дожидается обратных вызовов.
    if (s.source) s.source->stop();
    {
        const std::lock_guard lock(mutex_);
        source_.reset();
        device_.reset();
    }
    const std::lock_guard grab(grabMutex_);
    grabCompositor_.reset();
    grabDevice_.reset();
}

void RecorderImpl::discard(std::uint64_t serial, const Error& cause) {
    (void)guarded(ErrorCode::FileFailed, [&]() -> Error {
        if (Session* s = current(serial)) {
            stopCapture(*s);
            s->video.reset();
            s->encode.reset();
            s->folder.remove();
            session_.reset();
        }
        return {};
    });
    emitChanged();
    if (events_.aborted) {
        const Error error = guarded(ErrorCode::InvalidArgument, [&]() -> Error {
            events_.aborted(cause);
            return {};
        });
        if (error) journalError("record.event", error);
    }
    markFinished(serial);
}

void RecorderImpl::finalize(std::uint64_t serial) {
    RecordResult result;
    const Error failure = guarded(ErrorCode::MuxFailed, [&]() -> Error {
        Session* s = current(serial);
        if (!s) return Error{ErrorCode::InvalidArgument};
        if (s->video) s->video->stop();
        stopCapture(*s);
        EncodePipe::Outcome outcome;
        if (s->encode) outcome = s->encode->finish();
        s->video.reset();
        s->encode.reset();

        if (outcome.manifest.segments.empty()) {
            result.error = outcome.error ? outcome.error : Error{ErrorCode::CaptureFailed};
            // Пустую папку убираем; после отказа остатки не трогаем.
            if (outcome.error) result.fragments = s->folder.path();  // закрытых фрагментов в ней нет
            else s->folder.remove();
            return {};
        }
        float shown = 0;
        const auto progress = [this, &shown](float value) {
            {
                const std::lock_guard lock(mutex_);
                savingProgress_ = value;
            }
            if (value - shown < 0.05f) return;
            shown = value;
            emitChanged();
        };
        result = finalizeSession(
            {s->folder, std::move(outcome.manifest), s->request.folder, s->folder.path(), progress});
        if (outcome.error && !result.error) result.partial = true;
        return {};
    });
    if (failure && !result.error) {
        result.error = failure;
        if (Session* s = current(serial)) {
            result.fragments = s->folder.path();
            // Сборка до этого не дошла: о сохранённом знает только перечень на диске.
            (void)guarded(ErrorCode::FileFailed, [&]() -> Error {
                if (const auto manifest = loadManifest(result.fragments)) noteSaved(result, *manifest);
                return {};
            });
        }
    }
    session_.reset();
    {
        const std::lock_guard lock(mutex_);
        result.reason = stopReason_;
        (void)machine_.saved();
        savingProgress_ = 0;
        for (auto& channel : channels_) channel.lane.reset();
        journal("record.state", "idle");
    }
    if (result.error) journalError("record.finished", result.error);
    deliver(std::move(result));
    markFinished(serial);
}

void RecorderImpl::deliver(RecordResult result) {
    emitChanged();
    if (!events_.finished) return;
    const Error error = guarded(ErrorCode::InvalidArgument, [&]() -> Error {
        events_.finished(std::move(result));
        return {};
    });
    if (error) journalError("record.event", error);
}

}  // namespace sk::record
