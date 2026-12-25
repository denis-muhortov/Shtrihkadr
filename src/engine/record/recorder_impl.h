#pragma once
// Внутреннее устройство рекордера. Потоки:
//  control — очередь команд, отсчёт, таймеры, запуск и завершение конвейера, все события наружу;
//  video и encode — см. video_pipe.h и encode_pipe.h.
// Публичные методы только меняют состояние под mutex_ и ставят работу в очередь.
#include <array>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "../../core/session/timeline.h"
#include "../audio/audio_capture.h"
#include "../capture/frame_source.h"
#include "../encode/media_types.h"
#include "../render/compositor.h"
#include "../render/pointer_tracker.h"
#include "encode_pipe.h"
#include "recorder.h"
#include "session_store.h"
#include "video_pipe.h"

namespace sk::record {

inline constexpr std::size_t kSpeaker = 0;
inline constexpr std::size_t kMicrophone = 1;
inline constexpr std::size_t kChannelCount = 2;

struct Channel {
    bool on = false;
    bool failed = false;
    std::string requested;       // выбор пользователя; пусто — по умолчанию
    std::string pinned;          // конкретное устройство после первого открытия
    std::uint32_t revision = 0;  // растёт при смене выбора: захват переоткрывается
    float gain = 1;
    Ticks commanded = 0;         // когда велено открыть устройство, для журнала
    std::shared_ptr<AudioLane> lane;
};

// Строка журнала «record.audio speaker …»; имён и идентификаторов устройств в ней нет.
void journalAudio(std::size_t index, const char* what, std::optional<Ticks> elapsed = std::nullopt);

// Конвейер одного сеанса. Принадлежит потоку control. Порядок полей задаёт порядок разрушения.
struct Session {
    std::uint64_t serial = 0;
    RecordRequest request;
    std::unique_ptr<MediaFoundationScope> media;
    std::shared_ptr<GraphicsDevice> device;
    std::shared_ptr<FrameSource> source;
    std::unique_ptr<FrameQueue> queue;
    SessionFolder folder;
    std::unique_ptr<EncodePipe> encode;
    std::unique_ptr<VideoPipe> video;
    std::array<std::unique_ptr<AudioCapture>, kChannelCount> captures;
    std::array<std::uint32_t, kChannelCount> revisions{};
    std::array<std::uint64_t, kChannelCount> captureIds{};
    std::array<bool, kChannelCount> awaitingFirst{};  // открыто, первого блока ещё не было
    std::unique_ptr<AudioDeviceWatcher> devices;      // смена колонок по умолчанию

    DiskBudget budget;
    std::uint64_t sourceGeneration = 0;
    bool minimized = false;
    // Восстановление после сбоя захвата, пока висит PauseReason::SourceStalled.
    bool stalled = false;
    bool reopened = false;       // новый источник открыт, ждём его первый кадр
    Ticks nextReopen = 0;        // попытки не чаще раза в пару секунд
    Ticks reopenDeadline = 0;    // срок первого кадра
    int missingMonitor = 0;      // подряд идущие обходы без монитора источника
    std::optional<ErrorCode> reopenResult;  // в журнал попадает только смена исхода
    Ticks openDeadline = 0;    // 0 — источник ещё не открыт или первый кадр уже принят
    Ticks nextSecond = 0;
    Ticks nextWatch = 0;
    Ticks nextDisk = 0;
    Ticks nextDropCheck = 0;
    Ticks lastDiskNotice = 0;
    Ticks lastDropNotice = 0;
    std::int64_t droppedSeen = 0;
};

class RecorderImpl final : public Recorder, private VideoHost, private EncodeHost {
public:
    explicit RecorderImpl(RecorderEvents events);
    ~RecorderImpl() override;

    Readiness check(const RecordRequest& request) override;
    Transition start(RecordRequest request) override;
    Transition skipCountdown() override;
    Transition cancel() override;
    Transition pause() override;
    Transition resume() override;
    Transition stop(StopReason reason) override;
    void waitFinished() override;

    void setSpeaker(bool on) override { setChannel(kSpeaker, on); }
    void setMicrophone(bool on) override { setChannel(kMicrophone, on); }
    void setGain(float speaker, float microphone) override;
    void setInputDevice(const std::string& id) override { setDevice(kMicrophone, id); }
    void setOutputDevice(const std::string& id) override { setDevice(kSpeaker, id); }

    void setInk(std::shared_ptr<const std::vector<InkShape>> shapes) override;
    void setPointer(const PointerSettings& settings, bool reducedMotion) override;
    void setPointerSuppressed(bool suppressed) override;

    Transition beginMaskEdit() override;
    void applyMasks(const MaskSet& masks) override;
    void cancelMaskEdit() override;
    MaskSet masks() const override;

    Result<Image> grabFrame(bool forExport, bool includePointer, bool includeKeys) override;
    TargetState targetState() const override;

    void onSessionLocked(bool locked) override { onSystem(PauseReason::SessionLocked, locked); }
    void onSuspend(bool suspended) override { onSystem(PauseReason::SystemSuspended, suspended); }

    RecorderStatus status() const override;

private:
    // recorder.cpp
    void setChannel(std::size_t index, bool on);
    void setDevice(std::size_t index, const std::string& id);
    void syncLanesLocked();
    void applyLocked(const Transition& transition, const Error& cause = {ErrorCode::Cancelled});
    // Причина остановки запоминается только у принятого отказа: поздние ошибки её не подменяют.
    void failLocked(StopReason reason, const Error& cause);
    void postChangedLocked();
    void markFinished(std::uint64_t serial);

    // recorder_control.cpp
    void post(std::function<void()> job);
    void controlLoop();
    void runTimers();
    void watchSource(Session& s);
    void checkDisk(Session& s);
    void checkDropped(Session& s);
    void emitChanged();
    void emitNotice(Notice notice);

    // recorder_session.cpp
    void beginSession(std::uint64_t serial, const RecordRequest& request);
    void openPipeline(std::uint64_t serial);
    Error openCapture(Session& s);
    void pollFirstFrame(Session& s);
    Error acceptFirstFrame(Session& s, const SourceFrame& first);
    void abortStarting(std::uint64_t serial, const Error& cause);
    void suspendMedia(std::uint64_t serial);
    void resumeMedia(std::uint64_t serial, std::uint64_t run);
    void discard(std::uint64_t serial, const Error& cause);
    void finalize(std::uint64_t serial);
    void stopCapture(Session& s);
    void deliver(RecordResult result);
    Session* current(std::uint64_t serial);

    // recorder_audio.cpp
    void syncAudio(std::uint64_t serial);
    void channelFailed(std::size_t index, const Error& error);
    void followDefaultOutput(std::uint64_t serial);
    // true — закрепление сброшено: устройство по умолчанию уже другое.
    bool moveToDefault(std::size_t index);
    void noteFirstBlocks(Session& s);

    // recorder_source.cpp
    FrameSource::Callback sourceCallback(std::uint64_t serial, std::uint64_t generation);
    void sourceEvent(std::uint64_t serial, std::uint64_t generation, SourceEvent event, const Error& error);
    void sourceClosed();
    void sourceStalled(Session& s, const Error& error);
    void recoverSource(Session& s);
    void reopenSource(Session& s);
    bool acceptReopened(Session& s);
    void flagGeometry(Session& s);
    void onSystem(PauseReason reason, bool active);
    void openTracker(const CaptureTarget& target);
    void runTracker(bool run);
    void closeTracker();
    VideoClock videoClock() override;
    std::shared_ptr<FrameSource> videoSource() override;
    Scene videoScene(const SourceFrame& frame) override;
    bool videoSameRun(std::uint64_t run) override;
    void videoSkipped(std::int64_t frames, SkipCause cause) override {
        dropped_ += frames;
        meter_.skipped(frames, cause);
    }
    void videoComposed(Ticks spent) override { meter_.composed(spent); }
    void videoFailed(const Error& error) override;
    Ticks encodeDuration() override;
    void encodeProgress(std::int64_t frames, std::uint64_t bytes, Ticks spent) override;
    void encodeFailed(StopReason reason, const Error& error) override;

    const RecorderEvents events_;

    mutable std::mutex mutex_;
    std::condition_variable finished_;
    SessionMachine machine_;
    Timeline timeline_;
    std::uint64_t serial_ = 0;          // номер последнего начатого сеанса
    std::uint64_t finishedSerial_ = 0;  // номер последнего, чьи события уже доставлены
    std::uint64_t run_ = 0;
    StopReason stopReason_ = StopReason::None;
    std::array<Channel, kChannelCount> channels_;
    std::shared_ptr<const MaskSet> masks_;
    std::shared_ptr<const std::vector<InkShape>> ink_;
    PointerSettings pointer_;
    bool reducedMotion_ = false;
    bool suppressed_ = false;
    bool geometryFlagged_ = false;
    std::shared_ptr<FrameSource> source_;
    std::shared_ptr<GraphicsDevice> device_;
    CaptureTarget target_;
    RectI desktop_;  // положение монитора или области; окно спрашивается на каждом кадре
    int countdownLeft_ = 0;
    float savingProgress_ = 0;
    SizeI sourceSize_;
    OutputLayout layout_;
    EncoderKind encoder_ = EncoderKind::Software;
    std::optional<DiskForecast> disk_;
    std::atomic<std::int64_t> frames_{0};
    std::atomic<std::int64_t> dropped_{0};
    PipeMeter meter_;
    std::atomic<std::uint64_t> written_{0};
    std::atomic<int> composeFailures_{0};  // подряд; сбрасывается закодированным кадром

    // Трекер указателя берут поток видео, control и снимки. Порядок захвата: tracker → mutex_.
    std::mutex trackerMutex_;
    std::unique_ptr<PointerTracker> tracker_;

    // Отдельный композитор для снимков: снимок не должен ждать поток видео.
    std::mutex grabMutex_;
    std::unique_ptr<Compositor> grabCompositor_;
    std::shared_ptr<GraphicsDevice> grabDevice_;

    std::unique_ptr<Session> session_;  // только поток control

    std::mutex jobMutex_;
    std::condition_variable jobReady_;
    std::deque<std::function<void()>> jobs_;
    bool quit_ = false;
    std::uint64_t captureSerial_ = 0;  // только поток control
    std::thread control_;
};

}  // namespace sk::record
