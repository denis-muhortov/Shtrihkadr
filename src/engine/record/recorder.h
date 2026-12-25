#pragma once
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "../../core/audio/audio_lane.h"
#include "../../core/files/disk_budget.h"
#include "../../core/session/session_machine.h"
#include "../../core/settings/settings.h"
#include "../../core/video/image.h"
#include "../capture/capture_target.h"
#include "../encode/encoders.h"
#include "../render/scene.h"

namespace sk {

struct RecordRequest {
    CaptureTarget target;
    std::filesystem::path folder;     // папка видео на момент старта; дальнейшая смена её не касается
    std::filesystem::path sessions;   // папка приложения с перечнем незавершённых сеансов
    VideoSettings video;
    AudioSettings audio;
    PointerSettings pointer;
    bool reducedMotion = false;
    MaskSet masks;                    // проверенные до старта
};

// Предупреждение без смены состояния. Интерфейс показывает текст и действия из раздела 13.
enum class NoticeKind : std::uint8_t {
    MicrophoneLost, MicrophoneDenied, MicrophoneFailed, SpeakerLost, SpeakerFailed,
    DiskLow, FramesDropped, SoftwareEncoder,
};
struct Notice {
    NoticeKind kind;
    std::int64_t value = 0;  // DiskLow: секунды; FramesDropped: число кадров
};

struct RecordResult {
    Error error;                       // None — файл проверен и лежит по адресу file
    std::filesystem::path file;
    std::filesystem::path fragments;   // при ошибке: папка с сохранёнными фрагментами
    int savedFragments = 0;            // сколько закрытых фрагментов осталось в fragments
    Ticks savedDuration = 0;           // и их общая длина
    StopReason reason = StopReason::User;
    Ticks duration = 0;
    std::uint64_t bytes = 0;
    SizeI frame;
    bool partial = false;
    Image cover;                       // обложка из готового файла, маски уже внутри
};

// Снимок состояния для панели, трея и горячих клавиш.
struct RecorderStatus {
    SessionState state = SessionState::Idle;
    PauseReason pause = PauseReason::None;
    RejectReason resumeBlocker = RejectReason::None;
    bool sourceMinimized = false;
    int countdownLeft = 0;
    Ticks duration = 0;
    bool speaker = false;
    bool microphone = false;
    bool speakerFailed = false;
    bool microphoneFailed = false;
    // Устройство открыто и отдаёт звук прямо сейчас: канал не просто включён, он действительно пишется.
    bool speakerLive = false;
    bool microphoneLive = false;
    AudioLevel speakerLevel;
    AudioLevel microphoneLevel;
    std::size_t maskCount = 0;
    float savingProgress = 0;
    SizeI source;
    OutputLayout output;
    EncoderKind encoder = EncoderKind::Software;
    std::int64_t frames = 0;
    std::int64_t droppedFrames = 0;
    std::optional<DiskForecast> disk;
};

struct RecorderEvents {
    std::function<void()> changed;               // состояние, пауза, каналы, отсчёт; не каждый кадр
    std::function<void(Notice)> notice;
    std::function<void(RecordResult)> finished;  // ровно один раз на каждый сеанс, прошедший первый кадр
    std::function<void(Error)> aborted;          // до первого кадра: отмена (Cancelled) или причина отказа
};

// Одна активная видеозапись. Методы потокобезопасны и не ждут диска, кодировщика и устройств:
// тяжёлая работа идёт в потоках рекордера. События приходят из этих потоков.
class Recorder {
public:
    static std::unique_ptr<Recorder> create(RecorderEvents events);
    virtual ~Recorder() = default;  // активный сеанс останавливается и сохраняется

    // Проверки до отсчёта: источник и первый кадр, папка, место, кодировщик, устройства.
    // Выполняется синхронно в вызывающем рабочем потоке, ничего не создаёт на диске после возврата.
    struct Readiness {
        Error error;               // None — можно начинать
        EncoderCheck encoder;
        OutputLayout output;
        DiskForecast disk;
        Error speaker, microphone; // отказ канала не мешает начать без него
    };
    virtual Readiness check(const RecordRequest& request) = 0;

    virtual Transition start(RecordRequest request) = 0;
    virtual Transition skipCountdown() = 0;
    virtual Transition cancel() = 0;
    virtual Transition pause() = 0;
    virtual Transition resume() = 0;
    virtual Transition stop(StopReason reason = StopReason::User) = 0;
    virtual void waitFinished() = 0;             // для завершения приложения

    virtual void setSpeaker(bool on) = 0;
    virtual void setMicrophone(bool on) = 0;
    virtual void setGain(float speaker, float microphone) = 0;
    virtual void setInputDevice(const std::string& id) = 0;   // замена по выбору пользователя
    virtual void setOutputDevice(const std::string& id) = 0;

    virtual void setInk(std::shared_ptr<const std::vector<InkShape>> shapes) = 0;
    virtual void setPointer(const PointerSettings& settings, bool reducedMotion) = 0;
    virtual void setPointerSuppressed(bool suppressed) = 0;

    // Правка масок ролика: запись встаёт на «Паузу для проверки», действуют прежние маски.
    virtual Transition beginMaskEdit() = 0;
    virtual void applyMasks(const MaskSet& masks) = 0;  // геометрия сверяется с текущей
    virtual void cancelMaskEdit() = 0;
    virtual MaskSet masks() const = 0;

    // Свежий кадр источника в памяти. forExport применяет маски, рисунки и указатель; false —
    // исходник для окна проверки масок, сохранять и копировать его нельзя. includeKeys — подсказка
    // сочетания клавиш: она видна только в видео, поэтому в PNG её не просят.
    virtual Result<Image> grabFrame(bool forExport, bool includePointer, bool includeKeys) = 0;
    virtual TargetState targetState() const = 0;

    virtual void onSessionLocked(bool locked) = 0;
    virtual void onSuspend(bool suspended) = 0;

    virtual RecorderStatus status() const = 0;
};

}  // namespace sk
