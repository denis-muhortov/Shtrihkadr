#pragma once
// Поток кодирования: H.264 из очереди кадров, сведение звука двух дорожек, AAC и запись фрагментов.
#include <array>
#include <atomic>
#include <memory>
#include <thread>
#include <vector>

#include "../../core/audio/audio_lane.h"
#include "../../core/session/session_machine.h"
#include "../encode/encoders.h"
#include "../encode/segments.h"
#include "frame_queue.h"

namespace sk::record {

// Вызывается из потока кодирования.
class EncodeHost {
public:
    virtual Ticks encodeDuration() = 0;  // длительность ролика на сейчас; на паузе неподвижна
    virtual void encodeProgress(std::int64_t frames, std::uint64_t bytes, Ticks spent) = 0;
    virtual void encodeFailed(StopReason reason, const Error& error) = 0;

protected:
    ~EncodeHost() = default;
};

struct EncodeParts {
    std::unique_ptr<VideoEncoder> video;
    std::unique_ptr<AudioEncoder> audio;
    std::unique_ptr<SegmentWriter> writer;
    std::array<std::shared_ptr<AudioLane>, 2> lanes;
    int fps = 30;
};

class EncodePipe {
public:
    struct Outcome {
        Error error;  // первый отказ кодировщика или записи
        RecoveryManifest manifest;
    };

    EncodePipe(EncodeHost& host, FrameQueue& queue, EncodeParts parts);
    ~EncodePipe() { (void)finish(); }
    EncodePipe(const EncodePipe&) = delete;
    EncodePipe& operator=(const EncodePipe&) = delete;

    Error start();
    // Дописать очередь и звук ровно до конца видео, закрыть последний фрагмент. Поток видео уже стоит.
    Outcome finish();

private:
    void run();
    void encodeFrame(const FrameQueue::Item& item);
    void mixUpTo(std::int64_t target, bool last);
    void drain();
    void writeAll(std::vector<VideoPacket>& packets);
    void writeAll(std::vector<AudioPacket>& packets);
    void fail(StopReason reason, const Error& error);
    void writeFailed(const Error& error);

    EncodeHost& host_;
    FrameQueue& queue_;
    EncodeParts parts_;
    std::thread thread_;
    std::atomic<bool> finish_{false};
    bool started_ = false;

    // Только поток кодирования (после его завершения — вызывающий finish).
    Error error_;
    bool encoderBroken_ = false;
    bool writerBroken_ = false;
    std::int64_t lastFrame_ = -1;
    std::int64_t frames_ = 0;
    std::int64_t mixed_ = 0;  // сэмплов звука отдано кодировщику
    std::vector<float> mix_;
    std::vector<std::int16_t> pcm_;
};

}  // namespace sk::record
