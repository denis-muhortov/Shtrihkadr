// Публичные команды: короткая смена состояния под mutex_ и постановка работы потоку control.
#include <algorithm>
#include <chrono>

#include "../platform/clock.h"
#include "../platform/journal.h"
#include "recorder_impl.h"
#include "support.h"

namespace sk {

std::unique_ptr<Recorder> Recorder::create(RecorderEvents events) {
    try {
        return std::make_unique<record::RecorderImpl>(std::move(events));
    } catch (...) {
        journal("record.create_failed");
        return nullptr;
    }
}

namespace record {
namespace {

const char* stateName(SessionState state) {
    switch (state) {
        case SessionState::Idle: return "idle";
        case SessionState::Countdown: return "countdown";
        case SessionState::Starting: return "starting";
        case SessionState::Recording: return "recording";
        case SessionState::Paused: return "paused";
        case SessionState::Saving: return "saving";
    }
    return "unknown";
}

const char* targetName(TargetKind kind) {
    switch (kind) {
        case TargetKind::Monitor: return "monitor";
        case TargetKind::Window: return "window";
        case TargetKind::Region: return "region";
        case TargetKind::None: break;
    }
    return "none";
}

// Сборка многочасового ролика может идти долго, но ожидание всё равно не бесконечно.
constexpr std::chrono::minutes kFinishLimit{30};

}  // namespace

RecorderImpl::RecorderImpl(RecorderEvents events)
    : events_(std::move(events)), masks_(std::make_shared<MaskSet>()) {
    control_ = std::thread([this] { controlLoop(); });
}

RecorderImpl::~RecorderImpl() {
    // Активный сеанс сохраняется; отсчёт и ожидание первого кадра отменяются без файла.
    (void)stop(StopReason::AppExit);
    waitFinished();
    {
        const std::lock_guard lock(jobMutex_);
        quit_ = true;
    }
    jobReady_.notify_all();
    if (control_.joinable()) control_.join();
}

void RecorderImpl::syncLanesLocked() {
    for (auto& channel : channels_) {
        if (channel.lane) channel.lane->setTimeline(timeline_);
    }
}

void RecorderImpl::postChangedLocked() {
    post([this] { emitChanged(); });
}

void RecorderImpl::applyLocked(const Transition& transition, const Error& cause) {
    if (!transition.accepted) return;
    const std::uint64_t serial = serial_;
    if (transition.from != transition.to) journal("record.state", stateName(transition.to));
    switch (transition.action) {
        case SessionAction::SuspendMedia:
            ++run_;
            timeline_.pause(now());
            syncLanesLocked();
            post([this, serial] { suspendMedia(serial); });
            break;
        case SessionAction::Finalize:
            ++run_;
            timeline_.stop(now());
            syncLanesLocked();
            post([this, serial] { finalize(serial); });
            break;
        case SessionAction::DiscardAll:
            ++run_;
            countdownLeft_ = 0;
            post([this, serial, cause] { discard(serial, cause); });
            break;
        case SessionAction::OpenPipeline:
            countdownLeft_ = 0;
            post([this, serial] { openPipeline(serial); });
            break;
        default: break;
    }
    postChangedLocked();
}

void RecorderImpl::failLocked(StopReason reason, const Error& cause) {
    const Transition t = machine_.fail(reason);
    if (!t.accepted) return;
    stopReason_ = reason;
    applyLocked(t, cause);
}

void RecorderImpl::markFinished(std::uint64_t serial) {
    {
        const std::lock_guard lock(mutex_);
        finishedSerial_ = std::max(finishedSerial_, serial);
    }
    finished_.notify_all();
}

Transition RecorderImpl::start(RecordRequest request) {
    Transition transition{false, SessionState::Idle, SessionState::Idle, SessionAction::None,
                          RejectReason::SourceNotReady};
    (void)guarded(ErrorCode::InvalidArgument, [&]() -> Error {
        // Всё, что может бросить исключение, выделяется до смены состояния.
        std::array<std::shared_ptr<AudioLane>, kChannelCount> lanes{std::make_shared<AudioLane>(),
                                                                    std::make_shared<AudioLane>()};
        auto masks = std::make_shared<const MaskSet>(request.masks);
        auto shared = std::make_shared<const RecordRequest>(std::move(request));

        const std::lock_guard lock(mutex_);
        transition = machine_.start(shared->video.countdown);
        if (!transition.accepted) return {};
        const std::uint64_t serial = ++serial_;
        const RecordRequest& r = *shared;
        timeline_ = Timeline{};
        stopReason_ = StopReason::None;
        const std::array<bool, kChannelCount> on{r.audio.speaker, r.audio.microphone};
        const std::array<float, kChannelCount> gain{r.audio.outputGain, r.audio.inputGain};
        const std::array<const std::string*, kChannelCount> device{&r.audio.outputDevice, &r.audio.inputDevice};
        for (std::size_t i = 0; i < kChannelCount; ++i) {
            Channel& c = channels_[i];
            c.on = on[i];
            c.failed = false;
            c.requested = *device[i];
            c.pinned.clear();
            ++c.revision;
            c.commanded = now();
            c.gain = gain[i];
            c.lane = lanes[i];
            c.lane->setGain(c.gain);
            c.lane->setEnabled(c.on, 0);
        }
        masks_ = masks;
        geometryFlagged_ = false;
        pointer_ = r.pointer;
        reducedMotion_ = r.reducedMotion;
        target_ = r.target;
        countdownLeft_ = r.video.countdown;
        savingProgress_ = 0;
        sourceSize_ = {};
        layout_ = {};
        disk_.reset();
        frames_ = 0;
        dropped_ = 0;
        written_ = 0;
        composeFailures_ = 0;
        desktop_ = {};
        journal("record.source", targetName(r.target.kind));
        journal("record.state", stateName(transition.to));
        post([this, serial, shared] { beginSession(serial, *shared); });
        if (transition.action == SessionAction::OpenPipeline) {
            countdownLeft_ = 0;
            post([this, serial] { openPipeline(serial); });
        }
        postChangedLocked();
        return {};
    });
    return transition;
}

Transition RecorderImpl::skipCountdown() {
    const std::lock_guard lock(mutex_);
    const Transition t = machine_.skipCountdown();
    applyLocked(t);
    return t;
}

Transition RecorderImpl::cancel() {
    const std::lock_guard lock(mutex_);
    const Transition t = machine_.cancel();
    applyLocked(t);
    return t;
}

Transition RecorderImpl::pause() {
    const std::lock_guard lock(mutex_);
    const Transition t = machine_.pause();
    applyLocked(t);
    return t;
}

Transition RecorderImpl::resume() {
    const std::lock_guard lock(mutex_);
    const Transition t = machine_.resume();
    if (t.accepted) {
        // Шкала продолжится только после свежего кадра и открытия устройств (resumeMedia).
        const std::uint64_t serial = serial_;
        const std::uint64_t run = ++run_;
        journal("record.state", stateName(t.to));
        for (Channel& c : channels_) c.commanded = now();
        post([this, serial, run] { resumeMedia(serial, run); });
        postChangedLocked();
    }
    return t;
}

Transition RecorderImpl::stop(StopReason reason) {
    const std::lock_guard lock(mutex_);
    const Transition t = machine_.stop();
    if (t.accepted) stopReason_ = reason;
    applyLocked(t);
    return t;
}

void RecorderImpl::waitFinished() {
    // Из обработчика события ждать нельзя: сеанс закрывает тот же поток.
    if (std::this_thread::get_id() == control_.get_id()) return;
    std::unique_lock lock(mutex_);
    const std::uint64_t serial = serial_;
    if (!finished_.wait_for(lock, kFinishLimit, [this, serial] { return finishedSerial_ >= serial; })) {
        journal("record.finish_timeout");
    }
}

void RecorderImpl::setChannel(std::size_t index, bool on) {
    const std::lock_guard lock(mutex_);
    Channel& c = channels_[index];
    const bool enabling = on && (!c.on || c.failed);
    const bool changed = enabling || c.on != on;
    c.on = on;
    // Явное включение звука компьютера берёт нынешнее устройство по умолчанию: за время тишины наушники могли
    // смениться. Микрофон остаётся прежним (PRODUCT.md, раздел 5), новый берётся, только если прежний отказал.
    // Пауза и продолжение закрепление сохраняют.
    if (enabling) {
        if (index == kSpeaker || c.failed) c.pinned.clear();
        c.failed = false;
        ++c.revision;
        c.commanded = now();
    }
    if (changed && machine_.state() != SessionState::Idle) journalAudio(index, on ? "on" : "off");
    // Момент команды, а не открытия устройства: выключенное не должно попасть в ролик.
    if (c.lane) c.lane->setEnabled(on, now());
    const std::uint64_t serial = serial_;
    post([this, serial] { syncAudio(serial); });
    postChangedLocked();
}

void RecorderImpl::setDevice(std::size_t index, const std::string& id) {
    const std::lock_guard lock(mutex_);
    Channel& c = channels_[index];
    c.requested = id;
    c.pinned.clear();
    ++c.revision;
    c.failed = false;
    c.commanded = now();
    const std::uint64_t serial = serial_;
    post([this, serial] { syncAudio(serial); });
    postChangedLocked();
}

void RecorderImpl::setGain(float speaker, float microphone) {
    const std::lock_guard lock(mutex_);
    const std::array<float, kChannelCount> gain{speaker, microphone};
    for (std::size_t i = 0; i < kChannelCount; ++i) {
        channels_[i].gain = std::clamp(gain[i], 0.0f, 2.0f);
        if (channels_[i].lane) channels_[i].lane->setGain(channels_[i].gain);
    }
}

void RecorderImpl::setInk(std::shared_ptr<const std::vector<InkShape>> shapes) {
    const std::lock_guard lock(mutex_);
    ink_ = std::move(shapes);
}

void RecorderImpl::setPointer(const PointerSettings& settings, bool reducedMotion) {
    (void)guarded(ErrorCode::InvalidArgument, [&]() -> Error {
        const std::lock_guard tracker(trackerMutex_);
        {
            const std::lock_guard lock(mutex_);
            pointer_ = settings;
            reducedMotion_ = reducedMotion;
        }
        if (tracker_) tracker_->setOptions(settings);
        return {};
    });
}

void RecorderImpl::setPointerSuppressed(bool suppressed) {
    (void)guarded(ErrorCode::InvalidArgument, [&]() -> Error {
        const std::lock_guard tracker(trackerMutex_);
        {
            const std::lock_guard lock(mutex_);
            suppressed_ = suppressed;
        }
        if (tracker_) tracker_->setSuppressed(suppressed);
        return {};
    });
}

RecorderStatus RecorderImpl::status() const {
    RecorderStatus s;
    const std::lock_guard lock(mutex_);
    s.state = machine_.state();
    s.pause = machine_.pauseReason();
    s.resumeBlocker = machine_.resumeBlocker();
    s.sourceMinimized = machine_.sourceMinimized();
    s.countdownLeft = countdownLeft_;
    s.duration = timeline_.duration(now());
    s.speaker = channels_[kSpeaker].on;
    s.microphone = channels_[kMicrophone].on;
    s.speakerFailed = channels_[kSpeaker].failed;
    s.microphoneFailed = channels_[kMicrophone].failed;
    if (channels_[kSpeaker].lane) s.speakerLevel = channels_[kSpeaker].lane->level(now());
    if (channels_[kMicrophone].lane) s.microphoneLevel = channels_[kMicrophone].lane->level(now());
    const auto live = [&s](const Channel& c) {  // устройства открыты только при запуске и записи
        const bool open = s.state == SessionState::Starting || s.state == SessionState::Recording;
        return open && !c.failed && c.lane && c.lane->receiving(now());
    };
    s.speakerLive = live(channels_[kSpeaker]);
    s.microphoneLive = live(channels_[kMicrophone]);
    s.maskCount = masks_->masks.size();
    s.savingProgress = savingProgress_;
    s.source = sourceSize_;
    s.output = layout_;
    s.encoder = encoder_;
    s.frames = frames_;
    s.droppedFrames = dropped_;
    s.disk = disk_;
    return s;
}

}  // namespace record
}  // namespace sk
