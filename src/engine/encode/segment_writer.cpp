#include <algorithm>
#include <cstdio>
#include <deque>
#include <limits>
#include <memory>
#include <utility>

#include "../../core/base/text.h"
#include "../../core/video/pixel_convert.h"
#include "mf_util.h"
#include "segment_saver.h"
#include "segments.h"

namespace sk {
namespace {

// Предел памяти на один незакрытый фрагмент, если кодировщик перестал давать опорные кадры.
constexpr std::uint64_t kMaxBuffered = 512ull << 20;

// Первый AAC-блок, начинающийся не раньше кадра.
std::int64_t unitAt(std::int64_t frame, int fps) {
    return (ticksToSamples(frameToTicks(frame, fps)) + kAacFrame - 1) / kAacFrame;
}

// Пакеты незакрытого фрагмента держатся в памяти и пишутся одним проходом: незавершённый MP4 всё
// равно непригоден для восстановления, зато блоки звука точно раскладываются по границе. На диск их
// переносит SegmentSaver: здесь ожидания диска нет.
class Mp4SegmentWriter final : public SegmentWriter {
public:
    Mp4SegmentWriter(std::filesystem::path folder, RecoveryManifest initial, AudioFormat sound)
        : folder_(std::move(folder)), manifest_(std::move(initial)), audio_(std::move(sound)) {
        segmentFrames_ = (std::max<std::int64_t>)(1, kTarget * manifest_.fps / kTicksPerSecond);
    }

    Error open() {
        if (env_.error()) return env_.error();
        if (manifest_.fps <= 0 || manifest_.frame.empty()) return Error{ErrorCode::InvalidArgument};
        std::error_code ec;
        std::filesystem::create_directories(folder_, ec);
        if (ec) return Error{ErrorCode::FolderUnavailable, ec.value()};
        manifest_.state = ManifestState::Recording;
        if (!manifest_.segments.empty()) {
            const SegmentInfo& last = manifest_.segments.back();
            lastFrame_ = last.firstFrame + last.frameCount - 1;
            nextUnit_ = last.firstAudioUnit + last.audioUnitCount;
            lastUnit_ = nextUnit_ - 1;
            lastIndex_ = last.index;
        }
        if (const Error error = saveManifest(folder_, manifest_)) return error;
        saver_ = std::make_unique<SegmentSaver>(folder_, manifest_, audio_);
        return saver_->start();
    }

    bool wantsKey(std::int64_t frame) const override {
        if (frame == requested_) return true;
        std::int64_t start = -1;
        if (!next_.empty()) start = next_.front().frame;
        else if (!current_.empty()) start = current_.front().frame;

        bool want = false;
        if (requested_ > start) {
            // Запрошенный кадр ещё не вышел из кодировщика или потерян: повторяем раз в секунду.
            want = frame - requested_ >= manifest_.fps;
        } else {
            want = start < 0 || frame - start >= segmentFrames_;
        }
        if (want) requested_ = frame;
        return want;
    }

    Error write(VideoPacket packet, const VideoFormat& format) override {
        return run([&]() -> Error {
            if (packet.data.empty() || packet.frame <= lastFrame_ || format.frame != manifest_.frame) {
                return Error{ErrorCode::InvalidArgument};
            }
            if (format_.parameterSets.empty()) format_ = format;
            if (format_.parameterSets.empty()) {
                format_.parameterSets = inspectH264(packet.data.data(), packet.data.size()).parameterSets;
            }
            if (current_.empty() && next_.empty() && !packet.key) return Error{ErrorCode::InvalidArgument};
            lastFrame_ = packet.frame;
            buffered_ += packet.data.size();
            if (buffered_ > kMaxBuffered) return Error{ErrorCode::MuxFailed};
            place(std::move(packet));
            return advance(false);
        });
    }

    Error write(AudioPacket packet) override {
        return run([&]() -> Error {
            if (!manifest_.hasAudio || packet.data.empty() || packet.unit <= lastUnit_) {
                return Error{ErrorCode::InvalidArgument};
            }
            lastUnit_ = packet.unit;
            buffered_ += packet.data.size();
            if (buffered_ > kMaxBuffered) return Error{ErrorCode::MuxFailed};
            queue_.push_back(std::move(packet));
            return advance(false);
        });
    }

    Error finish() override {
        if (finished_) return failed_;
        const Error error = run([&]() -> Error { return advance(true); });
        finished_ = true;
        buffered_ = 0;  // принятое либо отдано на запись, либо потеряно из-за отказа
        // И после отказа: принятые раньше фрагменты дописываются, поток останавливается.
        const Error saved = saver_ ? saver_->finish() : Error{};
        if (!failed_) failed_ = saved;
        return error ? error : saved;
    }

    Error error() const override { return failed_ || !saver_ ? failed_ : saver_->error(); }

    std::uint64_t bytesWritten() const override {
        return buffered_ + (saver_ ? saver_->bytes() : 0);
    }

    RecoveryManifest manifest() const override { return saver_ ? saver_->manifest() : manifest_; }

private:
    template <class F>
    Error run(F&& body) {
        if (!failed_ && saver_) failed_ = saver_->error();
        if (failed_) return failed_;
        if (finished_) return Error{ErrorCode::InvalidArgument};
        const Error error = guarded(ErrorCode::MuxFailed, std::forward<F>(body));
        // Неверный аргумент не портит уже принятые данные.
        if (error && error.code != ErrorCode::InvalidArgument) failed_ = error;
        return error;
    }

    // next_ непуст — граница найдена, старый фрагмент ждёт звук.
    void place(VideoPacket packet) {
        const bool split = !current_.empty() && packet.key &&
                           packet.frame - current_.front().frame >= segmentFrames_;
        if (!next_.empty() || split) next_.push_back(std::move(packet));
        else current_.push_back(std::move(packet));
    }

    Error advance(bool finishing) {
        while (!next_.empty()) {
            const std::int64_t boundary = unitAt(next_.front().frame, manifest_.fps);
            // Отставший звук не должен копить видео без предела.
            const bool ready = finishing || !manifest_.hasAudio || lastUnit_ >= boundary - 1 ||
                               next_.back().frame - next_.front().frame >= 2 * segmentFrames_;
            if (!ready) return {};
            if (Error error = flush(boundary)) return error;
            std::vector<VideoPacket> pending = std::exchange(next_, {});
            for (VideoPacket& packet : pending) place(std::move(packet));
        }
        if (finishing && !current_.empty()) return flush((std::numeric_limits<std::int64_t>::max)());
        return {};
    }

    // Отдать current_ и звук до boundary на запись новым файлом.
    Error flush(std::int64_t boundary) {
        SegmentJob job;
        while (!queue_.empty() && queue_.front().unit < boundary) {
            job.sound.push_back(std::move(queue_.front()));
            queue_.pop_front();
        }
        const auto& sound = job.sound;
        job.info.index = ++lastIndex_;
        job.info.file = segmentFileName(job.info.index);
        job.info.firstFrame = current_.front().frame;
        job.info.frameCount = static_cast<std::int64_t>(current_.size());
        job.info.firstAudioUnit = sound.empty() ? nextUnit_ : sound.front().unit;
        job.info.audioUnitCount = sound.empty() ? 0 : sound.back().unit - sound.front().unit + 1;
        nextUnit_ = job.info.firstAudioUnit + job.info.audioUnitCount;
        job.format = format_;
        job.video = std::exchange(current_, {});
        for (const VideoPacket& p : job.video) job.bytes += p.data.size();
        for (const AudioPacket& p : sound) job.bytes += p.data.size();
        buffered_ -= job.bytes;
        return saver_->push(std::move(job));
    }

    MfEnv env_;
    std::filesystem::path folder_;
    RecoveryManifest manifest_;
    AudioFormat audio_;
    VideoFormat format_;
    std::vector<VideoPacket> current_;
    std::vector<VideoPacket> next_;
    std::deque<AudioPacket> queue_;
    std::int64_t segmentFrames_ = 1;
    std::int64_t lastFrame_ = -1;
    std::int64_t lastUnit_ = -1;
    std::int64_t nextUnit_ = 0;
    int lastIndex_ = 0;
    std::uint64_t buffered_ = 0;
    mutable std::int64_t requested_ = -1;
    Error failed_;
    bool finished_ = false;
    std::unique_ptr<SegmentSaver> saver_;  // последним: его поток останавливается раньше Media Foundation
};

}  // namespace

std::string segmentFileName(int index) {
    char name[32];
    std::snprintf(name, sizeof(name), "seg-%05d.mp4", index);
    return name;
}

Result<std::unique_ptr<SegmentWriter>> SegmentWriter::create(const std::filesystem::path& folder,
                                                             RecoveryManifest manifest, const AudioFormat& audio) {
    return guarded(ErrorCode::MuxFailed, [&]() -> Result<std::unique_ptr<SegmentWriter>> {
        auto writer = std::make_unique<Mp4SegmentWriter>(folder, std::move(manifest), audio);
        if (Error error = writer->open()) return error;
        return std::unique_ptr<SegmentWriter>(std::move(writer));
    });
}

}  // namespace sk
