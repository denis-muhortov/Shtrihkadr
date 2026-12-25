// Поток control: очередь работ, отсчёт, таймеры сеанса и доставка событий.
#include <chrono>

#include "../platform/clock.h"
#include "../platform/journal.h"
#include "recorder_impl.h"
#include "support.h"

namespace sk::record {
namespace {

constexpr std::chrono::milliseconds kStartingTick{10};
constexpr std::chrono::milliseconds kActiveTick{50};
constexpr std::chrono::milliseconds kIdleTick{500};
constexpr Ticks kWatchPeriod = 200 * kTicksPerMs;
constexpr Ticks kDiskPeriod = 2 * kTicksPerSecond;
constexpr Ticks kDropPeriod = 5 * kTicksPerSecond;
constexpr Ticks kDiskNoticePeriod = 60 * kTicksPerSecond;
constexpr Ticks kDropNoticePeriod = 30 * kTicksPerSecond;

}  // namespace

void RecorderImpl::post(std::function<void()> job) {
    {
        const std::lock_guard lock(jobMutex_);
        jobs_.push_back(std::move(job));
    }
    jobReady_.notify_one();
}

void RecorderImpl::controlLoop() {
    const ComScope com;
    std::chrono::milliseconds wait = kIdleTick;
    for (;;) {
        std::function<void()> job;
        {
            std::unique_lock lock(jobMutex_);
            jobReady_.wait_for(lock, wait, [this] { return quit_ || !jobs_.empty(); });
            if (!jobs_.empty()) {
                job = std::move(jobs_.front());
                jobs_.pop_front();
            } else if (quit_) {
                break;
            }
        }
        const Error error = guarded(ErrorCode::CaptureFailed, [&]() -> Error {
            if (job) job();
            runTimers();
            return {};
        });
        if (error) {
            journalError("record.control", error);
            // Неожиданный отказ управления не оставляет сеанс висеть.
            const std::lock_guard lock(mutex_);
            failLocked(StopReason::EncoderFailed, error);
        }
        wait = kIdleTick;
        if (session_) wait = session_->openDeadline != 0 ? kStartingTick : kActiveTick;
    }
    session_.reset();
}

void RecorderImpl::runTimers() {
    if (!session_) return;
    Session& s = *session_;
    const Ticks time = now();
    SessionState state = SessionState::Idle;
    {
        const std::lock_guard lock(mutex_);
        if (s.serial != serial_) return;
        state = machine_.state();
        if (state == SessionState::Countdown && time >= s.nextSecond) {
            s.nextSecond += kTicksPerSecond;
            if (--countdownLeft_ <= 0) applyLocked(machine_.countdownFinished());
            else postChangedLocked();
            return;
        }
    }
    noteFirstBlocks(s);
    if (state == SessionState::Starting) {
        if (s.openDeadline != 0) pollFirstFrame(s);
        return;
    }
    if (state != SessionState::Recording && state != SessionState::Paused) return;
    if (time >= s.nextWatch) {
        s.nextWatch = time + kWatchPeriod;
        watchSource(s);
    }
    if (time >= s.nextDisk) {
        s.nextDisk = time + kDiskPeriod;
        checkDisk(s);
    }
    if (time >= s.nextDropCheck) {
        s.nextDropCheck = time + kDropPeriod;
        checkDropped(s);
    }
}

void RecorderImpl::checkDisk(Session& s) {
    const auto free = diskFree(s.folder.path());
    std::optional<std::int64_t> low;
    {
        const std::lock_guard lock(mutex_);
        if (!free) {
            journal("record.disk", "lost");
            failLocked(StopReason::DiskLost, {ErrorCode::FolderUnavailable});
            return;
        }
        disk_ = forecastDisk(*free, written_, s.budget);
        if (disk_->state == DiskState::Critical) {
            journal("record.disk", "critical");
            failLocked(StopReason::DiskLow, {ErrorCode::DiskFull});
        } else if (disk_->state == DiskState::Low) {
            const Ticks time = now();
            if (s.lastDiskNotice == 0 || time - s.lastDiskNotice >= kDiskNoticePeriod) {
                s.lastDiskNotice = time;
                low = disk_->secondsLeft;
            }
        }
    }
    if (low) emitNotice({NoticeKind::DiskLow, *low});
}

void RecorderImpl::checkDropped(Session& s) {
    const std::int64_t total = dropped_;
    const std::int64_t fresh = total - s.droppedSeen;
    s.droppedSeen = total;
    const std::string steps = meter_.take();  // и без потерь: средние считаются за один период
    if (fresh <= 0) return;
    journal("record.dropped", std::to_string(fresh) + " " + steps);
    // Заметной считается потеря больше 1 % ожидаемых кадров за период.
    if (fresh * 100 <= kDropPeriod / kTicksPerSecond * s.request.video.fps) return;
    const Ticks time = now();
    if (s.lastDropNotice != 0 && time - s.lastDropNotice < kDropNoticePeriod) return;
    s.lastDropNotice = time;
    emitNotice({NoticeKind::FramesDropped, total});
}

void RecorderImpl::emitChanged() {
    if (!events_.changed) return;
    const Error error = guarded(ErrorCode::InvalidArgument, [&]() -> Error {
        events_.changed();
        return {};
    });
    if (error) journalError("record.event", error);
}

void RecorderImpl::emitNotice(Notice notice) {
    if (!events_.notice) return;
    const Error error = guarded(ErrorCode::InvalidArgument, [&]() -> Error {
        events_.notice(notice);
        return {};
    });
    if (error) journalError("record.event", error);
}

}  // namespace sk::record
