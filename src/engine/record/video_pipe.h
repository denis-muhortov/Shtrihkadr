#pragma once
// Поток видео: по шкале ролика берёт свежий кадр источника, собирает его и ставит в очередь.
#include <atomic>
#include <memory>
#include <optional>
#include <thread>

#include "../capture/frame_source.h"
#include "../render/compositor.h"
#include "../render/scene.h"
#include "frame_queue.h"
#include "pipe_meter.h"

namespace sk::record {

struct VideoClock {
    std::optional<Ticks> media;  // пусто — запись не идёт
    std::uint64_t run = 0;       // меняется на каждой паузе, продолжении и остановке
};

// То, что поток видео узнаёт у рекордера. Вызывается из потока видео.
class VideoHost {
public:
    virtual VideoClock videoClock() = 0;
    virtual std::shared_ptr<FrameSource> videoSource() = 0;
    virtual Scene videoScene(const SourceFrame& frame) = 0;
    virtual bool videoSameRun(std::uint64_t run) = 0;
    virtual void videoSkipped(std::int64_t frames, SkipCause cause) = 0;
    virtual void videoComposed(Ticks spent) = 0;
    virtual void videoFailed(const Error& error) = 0;

protected:
    ~VideoHost() = default;
};

class VideoPipe {
public:
    VideoPipe(VideoHost& host, FrameQueue& queue, std::unique_ptr<Compositor> compositor, OutputLayout layout,
              SizeI source, int fps);
    ~VideoPipe() { stop(); }
    VideoPipe(const VideoPipe&) = delete;
    VideoPipe& operator=(const VideoPipe&) = delete;

    // first — принятый первый кадр: он всегда становится кадром 0.
    Error start(SourceFrame first);
    void wake();
    void stop();

private:
    void run(SourceFrame first);
    void emit(const SourceFrame& frame, std::int64_t number, std::optional<std::uint64_t> run);
    OutputLayout layoutFor(SizeI source) const;
    void sleep(Ticks duration);

    VideoHost& host_;
    FrameQueue& queue_;
    std::unique_ptr<Compositor> compositor_;
    OutputLayout layout_;
    SizeI source_;
    int fps_;
    UniqueEvent wake_;
    UniqueEvent timer_;
    std::atomic<bool> stop_{false};
    std::thread thread_;
};

}  // namespace sk::record
