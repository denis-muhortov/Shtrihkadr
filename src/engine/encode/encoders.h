#pragma once
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../../core/video/image.h"
#include "media_types.h"

namespace sk {

enum class EncoderKind : std::uint8_t { Hardware, Software };

// Кто кодирует на самом деле: сведения самого кодировщика из реестра Windows, а не догадка по видеокартам.
struct EncoderIdentity {
    std::string name;    // пусто: Windows имени не сообщила
    std::string vendor;  // «VEN_10DE», только у аппаратных
    std::string id;      // CLSID
    int skipped = 0;     // сколько кандидатов до него не открылось и почему последний из них
    Error skippedError;
};

// Один H.264-кодировщик на весь сеанс: SDR, BT.709, без B-кадров, порядок выдачи совпадает с порядком подачи.
// Вход — кадр BGRA в памяти, внутри преобразуется в NV12. Принадлежит одному потоку.
class VideoEncoder {
public:
    static Result<std::unique_ptr<VideoEncoder>> create(const EncodeProfile& profile, EncoderKind kind);
    virtual ~VideoEncoder() = default;

    // forceKey — начать новый фрагмент с опорного кадра.
    virtual Error encode(const Image& frame, std::int64_t number, bool forceKey, std::vector<VideoPacket>& out) = 0;
    virtual Error drain(std::vector<VideoPacket>& out) = 0;
    virtual VideoFormat format() const = 0;  // parameterSets доступны после первого пакета
    virtual EncoderKind kind() const = 0;
    virtual EncoderIdentity identity() const = 0;
    // Итог пробного кодирования. Кандидат, который её не проходит, скоро перестаёт открываться.
    virtual void judge(const Error&) {}
};

// AAC-LC, 48 кГц, стерео. Один кодировщик на весь сеанс, поэтому на стыках фрагментов нет щелчков.
class AudioEncoder {
public:
    static Result<std::unique_ptr<AudioEncoder>> create(int bitrate);
    virtual ~AudioEncoder() = default;
    virtual Error encode(const std::int16_t* stereo, std::size_t frames, std::vector<AudioPacket>& out) = 0;
    virtual Error drain(std::vector<AudioPacket>& out) = 0;
    virtual AudioFormat format() const = 0;
};

// Проверка до отсчёта: кодирует несколько искусственных кадров и декодирует результат.
// Возвращает рабочий вид кодировщика и измеренное время на кадр.
struct EncoderCheck {
    EncoderKind kind = EncoderKind::Software;
    double msPerFrame = 0;
    bool realtime = true;  // укладывается в 70% интервала кадра
    Error hardware;        // почему выбран не аппаратный
    const char* hardwareStep = "";  // на чём он остановился; пусто — не открылся
    bool settled = true;   // ложь: отказ временный или остались непроверенные кандидаты, результат не запоминать
};
Result<EncoderCheck> checkEncoder(const EncodeProfile& profile, std::optional<EncoderKind> only = std::nullopt);

}  // namespace sk
