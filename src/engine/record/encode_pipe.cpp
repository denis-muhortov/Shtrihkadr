#include "encode_pipe.h"

#include <algorithm>

#include "../platform/clock.h"
#include "../platform/journal.h"
#include "../platform/thread_priority.h"
#include "support.h"

namespace sk::record {
namespace {

// Звук сводится с отставанием, чтобы буферы устройств успели прийти.
constexpr std::int64_t kAudioLag = kAudioRate / 5;
constexpr std::chrono::milliseconds kQueueWait{20};

}  // namespace

EncodePipe::EncodePipe(EncodeHost& host, FrameQueue& queue, EncodeParts parts)
    : host_(host), queue_(queue), parts_(std::move(parts)) {}

Error EncodePipe::start() {
    return guarded(ErrorCode::EncoderFailed, [&]() -> Error {
        mix_.resize(static_cast<std::size_t>(kAacFrame) * kAudioChannels);
        pcm_.resize(mix_.size());
        thread_ = std::thread([this] { run(); });
        started_ = true;
        return {};
    });
}

EncodePipe::Outcome EncodePipe::finish() {
    finish_ = true;
    queue_.wake();
    if (thread_.joinable()) thread_.join();
    Outcome outcome;
    outcome.error = error_;
    const Error copied = guarded(ErrorCode::MuxFailed, [&]() -> Error {
        if (parts_.writer) (void)parts_.writer->finish();  // повторный вызов безвреден; нужен, если drain() прервался
        if (parts_.writer) outcome.manifest = parts_.writer->manifest();
        return {};
    });
    if (copied && !outcome.error) outcome.error = copied;
    parts_.writer.reset();
    return outcome;
}

void EncodePipe::fail(StopReason reason, const Error& error) {
    journalError(reason == StopReason::DiskLost || reason == StopReason::DiskLow ? "record.write" : "record.encode", error);
    if (!error_) error_ = error;
    host_.encodeFailed(reason, error);
}

void EncodePipe::writeFailed(const Error& error) {
    writerBroken_ = true;
    fail(error.code == ErrorCode::DiskFull ? StopReason::DiskLow : StopReason::DiskLost, error);
}

void EncodePipe::writeAll(std::vector<VideoPacket>& packets) {
    for (auto& packet : packets) {
        if (writerBroken_) break;
        if (const Error e = parts_.writer->write(std::move(packet), parts_.video->format())) {
            writeFailed(e);
        }
    }
    packets.clear();
}

void EncodePipe::writeAll(std::vector<AudioPacket>& packets) {
    for (auto& packet : packets) {
        if (writerBroken_) break;
        if (const Error e = parts_.writer->write(std::move(packet))) {
            writeFailed(e);
        }
    }
    packets.clear();
}

void EncodePipe::encodeFrame(const FrameQueue::Item& item) {
    if (encoderBroken_ || writerBroken_) return;
    const Ticks began = now();
    std::vector<VideoPacket> packets;
    const Error e = parts_.video->encode(item.image, item.number, parts_.writer->wantsKey(item.number), packets);
    if (e) {
        encoderBroken_ = true;
        fail(StopReason::EncoderFailed, e);
        return;
    }
    lastFrame_ = item.number;
    ++frames_;
    writeAll(packets);
    host_.encodeProgress(frames_, parts_.writer->bytesWritten(), now() - began);
}

void EncodePipe::mixUpTo(std::int64_t target, bool last) {
    std::vector<AudioPacket> packets;
    while (!encoderBroken_ && !writerBroken_ && mixed_ < target) {
        const std::int64_t left = target - mixed_;
        if (left < kAacFrame && !last) break;
        const auto count = static_cast<std::size_t>(std::min<std::int64_t>(left, kAacFrame));
        std::fill(mix_.begin(), mix_.end(), 0.0f);
        for (const auto& lane : parts_.lanes) lane->mixInto(mixed_, mix_.data(), count);
        softLimit(mix_.data(), count);
        toPcm16(mix_.data(), pcm_.data(), count * kAudioChannels);
        mixed_ += static_cast<std::int64_t>(count);
        if (const Error e = parts_.audio->encode(pcm_.data(), count, packets)) {
            encoderBroken_ = true;
            fail(StopReason::EncoderFailed, e);
            return;
        }
        writeAll(packets);
    }
}

void EncodePipe::drain() {
    // Хвост звука — ровно до конца последнего кадра.
    if (lastFrame_ >= 0) mixUpTo(ticksToSamples(frameToTicks(lastFrame_ + 1, parts_.fps)), true);
    if (!encoderBroken_) {
        std::vector<VideoPacket> video;
        if (const Error e = parts_.video->drain(video)) fail(StopReason::EncoderFailed, e);
        writeAll(video);
        std::vector<AudioPacket> audio;
        if (const Error e = parts_.audio->drain(audio)) fail(StopReason::EncoderFailed, e);
        writeAll(audio);
    }
    // Даже после отказа закрываем текущий фрагмент: в нём принятый материал.
    if (const Error e = parts_.writer->finish()) {
        journalError("record.segment", e);
        if (!error_) error_ = e;
    }
}

void EncodePipe::run() {
    const ComScope com;
    const ThreadPriority priority;
    const Error error = guarded(ErrorCode::EncoderFailed, [&]() -> Error {
        for (;;) {
            const bool finishing = finish_;
            auto item = queue_.pop(finishing ? std::chrono::milliseconds{0} : kQueueWait);
            if (item) {
                encodeFrame(*item);
                queue_.release(std::move(item->image));
            }
            if (finishing) {
                if (!item) return {};
                continue;
            }
            // На паузе новых пакетов нет, а файл пишется в фоне: об отказе надо узнать и тогда.
            if (!writerBroken_) {
                if (const Error e = parts_.writer->error()) writeFailed(e);
            }
            mixUpTo(ticksToSamples(host_.encodeDuration()) - kAudioLag, false);
        }
    });
    if (error) fail(StopReason::EncoderFailed, error);
    // Фрагмент закрывается и после отказа выше.
    const Error tail = guarded(ErrorCode::EncoderFailed, [&]() -> Error {
        drain();
        return {};
    });
    if (tail) fail(StopReason::EncoderFailed, tail);
}

}  // namespace sk::record
