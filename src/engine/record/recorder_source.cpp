// Источник, маски, указатель, снимки и то, что у рекордера спрашивают потоки видео и кодирования.
#include "../platform/clock.h"
#include "../platform/journal.h"
#include "../platform/window_list.h"
#include "recorder_hooks.h"
#include "recorder_impl.h"
#include "support.h"

namespace sk::record {
namespace {

constexpr int kGrabWaitMs = 100;
constexpr int kComposeFailureLimit = 30;
constexpr Ticks kReopenPeriod = 2 * kTicksPerSecond;
constexpr Ticks kReopenFrameTimeout = 5 * kTicksPerSecond;
// При перенастройке дисплеев монитор на миг пропадает: отключённым он считается после ~2 с обходов.
constexpr int kMissingMonitorLimit = 10;

// Попытки повторяются всё время сбоя: в журнал идёт только новый исход.
void noteReopen(Session& s, ErrorCode code) {
    if (s.reopenResult == code) return;
    s.reopenResult = code;
    journal("record.reopen", errorName(code));
}

}  // namespace

FrameSource::Callback RecorderImpl::sourceCallback(std::uint64_t serial, std::uint64_t generation) {
    // Обратный вызов только ставит работу: так нет порядка захвата замков между источником и рекордером.
    return [this, serial, generation](SourceEvent event, Error error) {
        post([this, serial, generation, event, error] { sourceEvent(serial, generation, event, error); });
    };
}

void RecorderImpl::sourceEvent(std::uint64_t serial, std::uint64_t generation, SourceEvent event,
                               const Error& error) {
    Session* s = current(serial);
    if (!s || s->sourceGeneration != generation) return;
    switch (event) {
        case SourceEvent::Minimized: {
            if (s->minimized) return;
            s->minimized = true;
            const std::lock_guard lock(mutex_);
            applyLocked(machine_.interrupt(PauseReason::SourceMinimized), {ErrorCode::SourceMinimized});
            break;
        }
        case SourceEvent::Restored: {
            s->minimized = false;
            const std::lock_guard lock(mutex_);
            machine_.clearObstacle(PauseReason::SourceMinimized);  // продолжает только пользователь
            postChangedLocked();
            break;
        }
        case SourceEvent::Closed: sourceClosed(); break;
        case SourceEvent::Failed: sourceStalled(*s, error); break;
        case SourceEvent::GeometryChanged: flagGeometry(*s); break;
        case SourceEvent::FirstFrame:
            if (s->reopened) (void)acceptReopened(*s);
            break;
    }
}

void RecorderImpl::sourceClosed() {
    const std::lock_guard lock(mutex_);
    failLocked(target_.kind == TargetKind::Window ? StopReason::SourceClosed : StopReason::DisplayRemoved,
               {ErrorCode::SourceUnavailable});
}

void RecorderImpl::sourceStalled(Session& s, const Error& error) {
    if (!s.stalled) journalError("record.source_failed", error);
    const std::uint64_t serial = s.serial;
    bool starting = false;
    {
        const std::lock_guard lock(mutex_);
        starting = machine_.state() == SessionState::Starting;
        if (!starting) {
            const Transition t = machine_.interrupt(PauseReason::SourceStalled);
            applyLocked(t, error);
            if (t.accepted) {
                if (!s.stalled) {
                    s.stalled = true;
                    s.reopenResult.reset();
                    s.nextWatch = 0;  // первая попытка — без ожидания очередного обхода
                } else if (s.reopened) {
                    noteReopen(s, error.code);  // новый источник отказал, не дав кадра
                }
                s.reopened = false;
                s.missingMonitor = 0;
            }
        }
    }
    if (starting) abortStarting(serial, error);
}

// Отказавший захват сам не оживает и об отключении не сообщает, поэтому за источником следим здесь.
void RecorderImpl::recoverSource(Session& s) {
    const CaptureTarget& target = s.request.target;
    const TargetStatus status = inspectTarget(target).status;
    if (target.kind == TargetKind::Window) {
        if (status == TargetStatus::Gone) return sourceClosed();
        if (status == TargetStatus::Minimized) {
            sourceEvent(s.serial, s.sourceGeneration, SourceEvent::Minimized, {});
            return;
        }
        if (s.minimized) sourceEvent(s.serial, s.sourceGeneration, SourceEvent::Restored, {});
    } else if (!targetMonitor(target)) {
        if (++s.missingMonitor >= kMissingMonitorLimit) sourceClosed();
        return;
    }
    s.missingMonitor = 0;
    if (s.reopened) {
        if (acceptReopened(s) || now() < s.reopenDeadline) return;
        s.reopened = false;
        noteReopen(s, ErrorCode::CaptureFailed);
    }
    // Не Ready и при живом мониторе: например, область оказалась за экраном другого разрешения.
    // На потерянном видеоустройстве повторять нечего: им же собираются кадры ролика.
    if (status == TargetStatus::Ready && !s.device->lost() && now() >= s.nextReopen) reopenSource(s);
}

// Не ждёт кадра: его принимает acceptReopened по событию или на следующем обходе.
void RecorderImpl::reopenSource(Session& s) {
    s.nextReopen = now() + kReopenPeriod;
    if (s.source) s.source->stop();
    const std::uint64_t generation = ++s.sourceGeneration;
    const Error error = guarded(ErrorCode::CaptureFailed, [&]() -> Error {
        if (const auto& hook = recorderHooks().beforeReopen) {
            if (const Error failed = hook()) return failed;
        }
        auto source = FrameSource::open(s.device, s.request.target, sourceCallback(s.serial, generation));
        if (!source) return source.error();
        s.source = std::shared_ptr<FrameSource>(std::move(source).value());
        s.reopened = true;
        s.reopenDeadline = now() + kReopenFrameTimeout;
        const std::lock_guard lock(mutex_);
        source_ = s.source;
        return {};
    });
    if (error) noteReopen(s, error.code);
}

// Препятствие снимается только после первого кадра: открытый сеанс ещё не значит, что картинка вернулась.
// Запись при этом не продолжается — это делает пользователь.
bool RecorderImpl::acceptReopened(Session& s) {
    if (!s.source || !s.source->latest()) return false;
    flagGeometry(s);  // сначала маски: «Продолжить» не должно открыться раньше их проверки
    const RectI desktop = s.source->state().desktop;
    s.stalled = false;
    s.reopened = false;
    noteReopen(s, ErrorCode::None);
    const std::lock_guard lock(mutex_);
    desktop_ = desktop;
    machine_.clearObstacle(PauseReason::SourceStalled);
    postChangedLocked();
    return true;
}

void RecorderImpl::watchSource(Session& s) {
    if (!s.source) return;
    if (s.stalled) return recoverSource(s);
    if (const auto& hook = recorderHooks().captureFailure) {
        if (const Error failed = hook()) return sourceStalled(s, failed);
    }
    const TargetState state = s.source->state();
    if (state.status == TargetStatus::Gone) {
        // Монитор при перенастройке дисплеев пропадает на миг: о его отключении сообщает сам источник.
        if (s.request.target.kind == TargetKind::Window) sourceClosed();
        return;
    }
    if (state.status == TargetStatus::Minimized) {
        sourceEvent(s.serial, s.sourceGeneration, SourceEvent::Minimized, {});
        return;
    }
    if (s.minimized) sourceEvent(s.serial, s.sourceGeneration, SourceEvent::Restored, {});
    {
        const std::lock_guard lock(mutex_);
        desktop_ = state.desktop;
    }
    flagGeometry(s);
}

// На паузе поток видео стоит, поэтому смену геометрии замечает control.
void RecorderImpl::flagGeometry(Session& s) {
    if (!s.source) return;
    const auto frame = s.source->latest();
    if (!frame) return;
    const std::lock_guard lock(mutex_);
    sourceSize_ = frame->geometry.size;
    if (geometryFlagged_ || framePermitted(*masks_, frame->geometry)) return;
    geometryFlagged_ = true;
    applyLocked(machine_.interrupt(PauseReason::GeometryChanged), {ErrorCode::MaskGeometryChanged});
}

void RecorderImpl::onSystem(PauseReason reason, bool active) {
    const std::lock_guard lock(mutex_);
    if (active) {
        applyLocked(machine_.interrupt(reason), {ErrorCode::Cancelled});
    } else {
        machine_.clearObstacle(reason);
        postChangedLocked();
    }
}

Transition RecorderImpl::beginMaskEdit() {
    const std::lock_guard lock(mutex_);
    const Transition t = machine_.beginMaskEdit();
    applyLocked(t);
    return t;
}

void RecorderImpl::applyMasks(const MaskSet& masks) {
    const Error error = guarded(ErrorCode::MaskFailed, [&]() -> Error {
        const auto next = std::make_shared<const MaskSet>(masks);
        std::optional<GeometryKey> geometry;
        if (const auto source = videoSource()) {
            if (const auto frame = source->latest()) geometry = frame->geometry;
        }
        const std::lock_guard lock(mutex_);
        const SessionState state = machine_.state();
        if (state == SessionState::Idle || state == SessionState::Saving) return {};
        masks_ = next;
        if (geometry && !framePermitted(*next, *geometry)) {
            // Набор запоминается и здесь: пока его не проверят заново, кадр не выдаётся ни ролику, ни снимку.
            geometryFlagged_ = true;
            applyLocked(machine_.interrupt(PauseReason::GeometryChanged), {ErrorCode::MaskGeometryChanged});
            return Error{ErrorCode::MaskGeometryChanged};
        }
        geometryFlagged_ = false;
        machine_.endMaskEdit();
        machine_.clearObstacle(PauseReason::GeometryChanged);
        machine_.clearObstacle(PauseReason::MaskFailure);
        postChangedLocked();
        return {};
    });
    if (error) journalError("record.masks", error);
}

void RecorderImpl::cancelMaskEdit() {
    const std::lock_guard lock(mutex_);
    machine_.endMaskEdit();
    postChangedLocked();
}

MaskSet RecorderImpl::masks() const {
    const std::lock_guard lock(mutex_);
    return *masks_;
}

void RecorderImpl::openTracker(const CaptureTarget& target) {
    const std::lock_guard tracker(trackerMutex_);
    tracker_ = PointerTracker::create();
    if (!tracker_) return;
    PointerSettings settings;
    bool suppressed = false;
    {
        const std::lock_guard lock(mutex_);
        settings = pointer_;
        suppressed = suppressed_;
    }
    tracker_->setTarget(target);
    tracker_->setOptions(settings);
    tracker_->setSuppressed(suppressed);
}

void RecorderImpl::runTracker(bool run) {
    const std::lock_guard tracker(trackerMutex_);
    if (!tracker_) return;
    if (run) tracker_->start();
    else tracker_->stop();
}

void RecorderImpl::closeTracker() {
    const std::lock_guard tracker(trackerMutex_);
    if (tracker_) tracker_->stop();
    tracker_.reset();
}

VideoClock RecorderImpl::videoClock() {
    const std::lock_guard lock(mutex_);
    VideoClock clock;
    clock.run = run_;
    if (machine_.state() == SessionState::Recording && timeline_.running()) clock.media = timeline_.toMedia(now());
    return clock;
}

std::shared_ptr<FrameSource> RecorderImpl::videoSource() {
    const std::lock_guard lock(mutex_);
    return source_;
}

Scene RecorderImpl::videoScene(const SourceFrame& frame) {
    Scene scene;
    PointerSettings settings;
    CaptureTarget target;
    RectI desktop;
    bool reduced = false;
    {
        const std::lock_guard lock(mutex_);
        scene.masks = masks_;
        scene.ink = ink_;
        settings = pointer_;
        reduced = reducedMotion_;
        target = target_;
        desktop = desktop_;
        sourceSize_ = frame.geometry.size;
    }
    scene.pointerStyle = pointerStyle(settings, frame.geometry.dpi, reduced);
    if (target.kind == TargetKind::Window) desktop = windowFrame(target.window);
    const std::lock_guard tracker(trackerMutex_);
    if (tracker_) scene.pointer = tracker_->sample(desktop, now());
    return scene;
}

bool RecorderImpl::videoSameRun(std::uint64_t run) {
    const std::lock_guard lock(mutex_);
    return run == run_ && machine_.state() == SessionState::Recording;
}

void RecorderImpl::videoFailed(const Error& error) {
    const int failures = ++composeFailures_;
    if (failures == 1) journalError("record.compose", error);
    const std::lock_guard lock(mutex_);
    if (error.code == ErrorCode::MaskGeometryChanged) {
        geometryFlagged_ = true;
        applyLocked(machine_.interrupt(PauseReason::GeometryChanged), error);
    } else if (error.code == ErrorCode::MaskFailed || masks_->active()) {
        // При активных масках любой сбой сборки кадра считается отказом защиты.
        applyLocked(machine_.interrupt(PauseReason::MaskFailure), error);
    } else if (error.code == ErrorCode::GraphicsDeviceLost || failures >= kComposeFailureLimit) {
        failLocked(StopReason::EncoderFailed, error);
    }
}

Ticks RecorderImpl::encodeDuration() {
    const std::lock_guard lock(mutex_);
    return timeline_.duration(now());
}

void RecorderImpl::encodeProgress(std::int64_t frames, std::uint64_t bytes, Ticks spent) {
    meter_.encoded(spent);
    frames_ = frames;
    written_ = bytes;
    composeFailures_ = 0;
}

void RecorderImpl::encodeFailed(StopReason reason, const Error& error) {
    const std::lock_guard lock(mutex_);
    failLocked(reason, error);
}

Result<Image> RecorderImpl::grabFrame(bool forExport, bool includePointer, bool includeKeys) {
    std::shared_ptr<FrameSource> source;
    std::shared_ptr<GraphicsDevice> device;
    {
        const std::lock_guard lock(mutex_);
        source = source_;
        device = device_;
    }
    if (!source || !device) return Error{ErrorCode::SourceUnavailable};
    Result<Image> image{Error{ErrorCode::CaptureFailed}};
    const Error error = guarded(ErrorCode::CaptureFailed, [&]() -> Error {
        const auto frame = source->waitFresh(now(), kGrabWaitMs);
        if (!frame) return frame.error();
        const std::lock_guard grab(grabMutex_);
        if (!grabCompositor_ || grabDevice_ != device) {
            auto compositor = Compositor::create(device);
            if (!compositor) return compositor.error();
            grabCompositor_ = std::move(compositor).value();
            grabDevice_ = device;
        }
        if (!forExport) {
            image = grabCompositor_->readSource(frame.value());
            return {};
        }
        Scene scene = videoScene(frame.value());
        if (!includePointer) {
            scene.pointer = {};
            scene.pointerStyle.cursor = false;
            scene.pointerStyle.halo = false;
            scene.pointerStyle.clicks = false;
        }
        if (!includeKeys) {
            scene.pointer.hint.clear();
            scene.pointerStyle.hints = false;
        }
        if (scene.masks && !framePermitted(*scene.masks, frame->geometry)) {
            return Error{ErrorCode::MaskGeometryChanged};
        }
        image = grabCompositor_->composeShot(frame.value(), scene);
        return {};
    });
    if (error) return error;
    return image;
}

TargetState RecorderImpl::targetState() const {
    std::shared_ptr<FrameSource> source;
    {
        const std::lock_guard lock(mutex_);
        source = source_;
    }
    return source ? source->state() : TargetState{};
}

}  // namespace sk::record
