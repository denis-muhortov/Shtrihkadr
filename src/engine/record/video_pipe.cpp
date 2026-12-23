#include "video_pipe.h"

#include <algorithm>

#include "../../core/session/timeline.h"
#include "support.h"

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

namespace sk::record {
namespace {

constexpr DWORD kIdleWaitMs = 20;

UniqueEvent makeTimer() {
    // Обычный таймер округляет до ~15 мс, и при 30 к/с кадры пропускались бы.
    HANDLE timer = ::CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                            TIMER_ALL_ACCESS);
    if (!timer) timer = ::CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS);
    return UniqueEvent(timer);
}

}  // namespace

VideoPipe::VideoPipe(VideoHost& host, FrameQueue& queue, std::unique_ptr<Compositor> compositor,
                     OutputLayout layout, SizeI source, int fps)
    : host_(host), queue_(queue), compositor_(std::move(compositor)), layout_(layout), source_(source), fps_(fps),
      wake_(makeEvent()), timer_(makeTimer()) {}

Error VideoPipe::start(SourceFrame first) {
    if (!wake_ || !timer_) return Error{ErrorCode::CaptureFailed, static_cast<std::int32_t>(E_OUTOFMEMORY)};
    return guarded(ErrorCode::CaptureFailed, [&]() -> Error {
        thread_ = std::thread([this, frame = std::move(first)]() mutable { run(std::move(frame)); });
        return {};
    });
}

void VideoPipe::wake() {
    if (wake_) ::SetEvent(wake_.get());
}

void VideoPipe::stop() {
    stop_ = true;
    wake();
    if (thread_.joinable()) thread_.join();
}

OutputLayout VideoPipe::layoutFor(SizeI source) const {
    if (source == source_) return layout_;
    // Размер источника изменился: кадр ролика прежний, изображение вписывается по центру.
    return {layout_.frame, fitInside(source, layout_.frame)};
}

void VideoPipe::emit(const SourceFrame& frame, std::int64_t number, std::optional<std::uint64_t> run) {
    auto buffer = queue_.acquire(layout_.frame);
    if (!buffer) {
        host_.videoSkipped(1);
        return;
    }
    const Error error = guarded(ErrorCode::CaptureFailed, [&]() -> Error {
        const Scene scene = host_.videoScene(frame);
        if (scene.masks && !framePermitted(*scene.masks, frame.geometry)) {
            return Error{ErrorCode::MaskGeometryChanged, 0};
        }
        return compositor_->composeVideo(frame, scene, layoutFor(frame.geometry.size), *buffer);
    });
    if (error) {
        queue_.release(std::move(*buffer));
        host_.videoFailed(error);
        return;
    }
    // Пауза или стоп за время сборки: кадр мог захватить уже скрытое содержимое.
    if (run && !host_.videoSameRun(*run)) {
        queue_.release(std::move(*buffer));
        return;
    }
    queue_.push(std::move(*buffer), number);
}

void VideoPipe::sleep(Ticks duration) {
    LARGE_INTEGER due{};
    due.QuadPart = -std::max<Ticks>(duration, 1);
    if (!::SetWaitableTimer(timer_.get(), &due, 0, nullptr, nullptr, FALSE)) {
        ::WaitForSingleObject(wake_.get(), 1);
        return;
    }
    const HANDLE handles[] = {wake_.get(), timer_.get()};
    ::WaitForMultipleObjects(2, handles, FALSE, 100);
}

void VideoPipe::run(SourceFrame first) {
    const ComScope com;
    FramePacer pacer(fps_);
    std::int64_t skipped = 0;
    emit(first, 0, std::nullopt);
    (void)pacer.poll(0);
    first.texture = nullptr;
    while (!stop_) {
        const Error error = guarded(ErrorCode::CaptureFailed, [&]() -> Error {
            const VideoClock clock = host_.videoClock();
            if (!clock.media) {
                ::WaitForSingleObject(wake_.get(), kIdleWaitMs);
                return {};
            }
            const auto due = pacer.poll(*clock.media);
            if (!due) {
                sleep(pacer.nextDue() - *clock.media);
                return {};
            }
            if (pacer.skipped() != skipped) {
                host_.videoSkipped(pacer.skipped() - skipped);
                skipped = pacer.skipped();
            }
            const auto source = host_.videoSource();
            if (!source) return {};
            if (const auto frame = source->latest()) emit(*frame, due->frame, clock.run);
            return {};
        });
        if (error) {
            host_.videoFailed(error);
            ::WaitForSingleObject(wake_.get(), kIdleWaitMs);
        }
    }
}

}  // namespace sk::record
