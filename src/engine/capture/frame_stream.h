#pragma once
// Внутренняя часть FrameSource. Живёт под shared_ptr: обработчики WGC держат weak_ptr, сторожевой
// поток — shared_ptr, поэтому объект не исчезает под работающим кодом.
#include "frame_source.h"  // первым: windows.h и unknwn.h должны предшествовать C++/WinRT

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

#include <winrt/Windows.Graphics.Capture.h>

#include "texture_pool.h"

namespace sk {

class FrameStream : public std::enable_shared_from_this<FrameStream> {
public:
    FrameStream(std::shared_ptr<GraphicsDevice> device, CaptureTarget target, FrameSource::Callback callback);
    ~FrameStream();
    FrameStream(const FrameStream&) = delete;
    FrameStream& operator=(const FrameStream&) = delete;

    Error start();  // сеанс WGC и сторожевой поток
    void stop();
    std::optional<SourceFrame> latest() const;
    Result<SourceFrame> waitFresh(Ticks notBefore, int timeoutMs);
    TargetState state() const;

private:
    struct Event {
        SourceEvent kind;
        Error error;
    };
    using Events = std::vector<Event>;
    using Pool = winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool;

    Error openSession();
    void closeSession();
    void onFrame(const Pool& pool);
    void takeFrame(const Pool& pool, Events& events);
    void copyFrame(const winrt::Windows::Graphics::Capture::Direct3D11CaptureFrame& frame, SizeI contentSize,
                   Events& events);
    unsigned currentDpi() const;  // 0 — узнать не удалось
    void publish(winrt::com_ptr<ID3D11Texture2D> texture, const GeometryKey& geometry, Ticks time, Events& events);
    void watch();
    void inspect(Events& events);
    void inspectWindowTarget(Events& events);
    void inspectMonitorTarget(Events& events);
    void updateDisplay(unsigned dpi, Rotation rotation, Events& events);
    void close(Events& events);
    void fail(Error error, Events& events);
    void dispatch(const Events& events);

    const std::shared_ptr<GraphicsDevice> device_;
    const CaptureTarget target_;
    const FrameSource::Callback callback_;

    // Объекты WGC, пул текстур и обработка кадра.
    std::mutex frameMutex_;
    winrt::Windows::Graphics::Capture::GraphicsCaptureItem item_{nullptr};
    Pool pool_{nullptr};
    winrt::Windows::Graphics::Capture::GraphicsCaptureSession session_{nullptr};
    winrt::event_token arrivedToken_{};
    winrt::event_token closedToken_{};
    SizeI poolSize_;
    TexturePool textures_;

    // Опубликованное состояние.
    mutable std::mutex stateMutex_;
    std::condition_variable changed_;
    std::optional<SourceFrame> latest_;
    std::optional<GeometryKey> lastGeometry_;
    std::uint64_t sequence_ = 0;
    Error failure_;
    bool closed_ = false;
    bool minimized_ = false;
    unsigned dpi_ = 96;
    Rotation rotation_ = Rotation::Deg0;
    SizeI monitorSize_;

    std::atomic<HMONITOR> monitor_{nullptr};  // меняет сторожевой поток, читает поток кадров
    int monitorMisses_ = 0;

    std::recursive_timed_mutex callbackMutex_;
    std::atomic<bool> stopping_{false};

    std::mutex watchMutex_;
    std::condition_variable watchWake_;
    bool watchDone_ = false;
    std::thread watchdog_;
};

}  // namespace sk
