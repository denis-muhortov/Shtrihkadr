// Сторожевой поток: то, о чём WGC не сообщает сам (сворачивание, закрытие, монитор, DPI).
#include <chrono>

#include "../platform/journal.h"
#include "frame_stream.h"

namespace sk {
namespace {

constexpr auto kPeriod = std::chrono::milliseconds(200);
constexpr int kMonitorMisses = 2;  // при перенастройке дисплеев монитор на миг пропадает из списка
constexpr auto kStopWait = std::chrono::seconds(2);

}  // namespace

void FrameStream::watch() {
    const ComScope com;
    std::unique_lock lock(watchMutex_);
    while (!watchWake_.wait_for(lock, kPeriod, [this] { return stopping_.load(); })) {
        lock.unlock();
        try {
            Events events;
            inspect(events);
            dispatch(events);
        } catch (const winrt::hresult_error& error) {
            journalError("capture.watch_failed", hrError(ErrorCode::CaptureFailed, error.code()));
        } catch (const std::exception&) {
            journal("capture.watch_failed");
        }
        lock.lock();
    }
    watchDone_ = true;
    watchWake_.notify_all();
}

void FrameStream::inspect(Events& events) {
    {
        const std::lock_guard lock(stateMutex_);
        if (closed_ || failure_) return;
    }
    if (device_->lost()) {
        fail(Error{ErrorCode::GraphicsDeviceLost}, events);
    } else if (target_.kind == TargetKind::Window) {
        inspectWindowTarget(events);
    } else {
        inspectMonitorTarget(events);
    }
}

void FrameStream::inspectWindowTarget(Events& events) {
    const TargetState now = inspectTarget(target_);
    if (now.status == TargetStatus::Gone) {
        close(events);
        return;
    }
    const bool minimized = now.status == TargetStatus::Minimized;
    {
        const std::lock_guard lock(stateMutex_);
        if (minimized != minimized_) {
            minimized_ = minimized;
            events.push_back(minimized ? Event{SourceEvent::Minimized, Error{ErrorCode::SourceMinimized}}
                                       : Event{SourceEvent::Restored, {}});
            changed_.notify_all();
        }
    }
    if (!minimized) updateDisplay(now.geometry.dpi, Rotation::Deg0, events);
}

void FrameStream::inspectMonitorTarget(Events& events) {
    const auto monitor = targetMonitor(target_);
    if (!monitor) {
        // Имя на месте, а дисплей под ним другой: ждать нечего, чужой экран в ролик не попадает.
        const bool replaced = findMonitor(target_.monitorDevice).has_value();
        if (replaced || ++monitorMisses_ >= kMonitorMisses) close(events);
        return;
    }
    monitorMisses_ = 0;
    {
        const std::lock_guard lock(stateMutex_);
        monitorSize_ = monitor->bounds.size();
    }
    updateDisplay(monitor->dpi, monitor->rotation, events);
    if (monitor->handle != monitor_.load() && !stopping_) {
        // Тот же дисплей с новым дескриптором: прежний сеанс молча перестал бы обновляться.
        monitor_ = monitor->handle;
        closeSession();
        if (const Error error = openSession()) fail(error, events);
    }
}

// Смена DPI или поворота без новых кадров тоже должна дойти до проверки масок.
void FrameStream::updateDisplay(unsigned dpi, Rotation rotation, Events& events) {
    const std::lock_guard lock(stateMutex_);
    if (dpi == dpi_ && rotation == rotation_) return;
    dpi_ = dpi;
    rotation_ = rotation;
    if (!latest_) return;
    latest_->geometry.dpi = dpi;
    latest_->geometry.rotation = rotation;
    latest_->sequence = ++sequence_;
    lastGeometry_ = latest_->geometry;
    events.push_back({SourceEvent::GeometryChanged, {}});
    changed_.notify_all();
}

void FrameStream::stop() {
    stopping_ = true;
    {
        // Дождаться идущего обратного вызова, но не бесконечно: вызывающий может держать замок,
        // которого этот вызов и ждёт.
        std::unique_lock callbacks(callbackMutex_, std::defer_lock);
        if (!callbacks.try_lock_for(kStopWait)) journal("capture.stop_timeout", "callback");
    }
    {
        const std::lock_guard lock(stateMutex_);
        changed_.notify_all();
    }
    if (watchdog_.joinable()) {
        bool finished = false;
        if (watchdog_.get_id() != std::this_thread::get_id()) {
            std::unique_lock lock(watchMutex_);
            watchWake_.notify_all();
            finished = watchWake_.wait_for(lock, kStopWait, [this] { return watchDone_; });
        }
        // Отсоединённый поток держит shared_ptr и завершится сам.
        if (finished) {
            watchdog_.join();
        } else {
            watchdog_.detach();
        }
    }
    closeSession();
}

}  // namespace sk
