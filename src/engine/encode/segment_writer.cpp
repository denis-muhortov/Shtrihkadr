#include <algorithm>
#include <cstdio>
#include <deque>
#include <limits>
#include <utility>

#include "../../core/base/text.h"
#include "../../core/video/pixel_convert.h"
#include "../platform/clock.h"
#include "../platform/journal.h"
#include "mp4_writer.h"
#include "segments.h"

namespace sk {
namespace {

// Предел памяти на один незакрытый фрагмент, если кодировщик перестал давать опорные кадры.
constexpr std::uint64_t kMaxBuffered = 512ull << 20;

// Запись фрагмента дольше этого попадает в журнал: пока она идёт, кадры ждут в очереди.
constexpr Ticks kSlowFlush = 50 * kTicksPerMs;

// Первый AAC-блок, начинающийся не раньше кадра.
std::int64_t unitAt(std::int64_t frame, int fps) {
    return (ticksToSamples(frameToTicks(frame, fps)) + kAacFrame - 1) / kAacFrame;
}

// Пакеты незакрытого фрагмента держатся в памяти и пишутся одним проходом: незавершённый MP4 всё
// равно непригоден для восстановления, зато блоки звука точно раскладываются по границе.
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
        }
        return saveManifest(folder_, manifest_);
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
        return error;
    }

    std::uint64_t bytesWritten() const override {
        std::uint64_t total = buffered_;
        for (const SegmentInfo& s : manifest_.segments) total += s.bytes;
        return total;
    }

    const RecoveryManifest& manifest() const override { return manifest_; }

private:
    template <class F>
    Error run(F&& body) {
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
            const Ticks began = now();
            if (Error error = flush(boundary)) return error;
            const Ticks spent = now() - began;
            if (spent > kSlowFlush) journal("record.stall", "ms=" + std::to_string(spent / kTicksPerMs));
            std::vector<VideoPacket> pending = std::exchange(next_, {});
            for (VideoPacket& packet : pending) place(std::move(packet));
        }
        if (finishing && !current_.empty()) return flush((std::numeric_limits<std::int64_t>::max)());
        return {};
    }

    // Записать current_ и звук до boundary в новый файл и внести его в список.
    Error flush(std::int64_t boundary) {
        std::vector<AudioPacket> sound;
        while (!queue_.empty() && queue_.front().unit < boundary) {
            sound.push_back(std::move(queue_.front()));
            queue_.pop_front();
        }
        SegmentInfo info;
        info.index = manifest_.segments.empty() ? 1 : manifest_.segments.back().index + 1;
        info.file = segmentFileName(info.index);
        info.firstFrame = current_.front().frame;
        info.frameCount = static_cast<std::int64_t>(current_.size());
        info.firstAudioUnit = sound.empty() ? nextUnit_ : sound.front().unit;
        info.audioUnitCount = sound.empty() ? 0 : sound.back().unit - sound.front().unit + 1;

        const std::filesystem::path file = folder_ / toWide(info.file);
        Error error = writeFile(file, sound, info.firstAudioUnit);
        std::error_code ec;
        if (!error) {
            info.bytes = std::filesystem::file_size(file, ec);
            if (ec || info.bytes == 0) error = Error{ErrorCode::MuxFailed, ec.value()};
        }
        if (error) {
            std::filesystem::remove(file, ec);
            return error;
        }
        for (const VideoPacket& p : current_) buffered_ -= p.data.size();
        for (const AudioPacket& p : sound) buffered_ -= p.data.size();
        current_.clear();
        nextUnit_ = info.firstAudioUnit + info.audioUnitCount;
        manifest_.segments.push_back(std::move(info));
        return saveManifest(folder_, manifest_);
    }

    Error writeFile(const std::filesystem::path& file, const std::vector<AudioPacket>& sound,
                    std::int64_t firstUnit) {
        winrt::com_ptr<IMFMediaType> videoType, audioType;
        HRESULT hr = makeH264Type(format_, videoType);
        if (SUCCEEDED(hr) && !sound.empty()) hr = makeAacType(audio_, audioType);
        Mp4Writer writer;
        if (SUCCEEDED(hr)) hr = writer.open(file, videoType.get(), audioType.get());

        const std::int64_t base = current_.front().frame;
        const auto videoTime = [&](std::size_t i) { return frameToTicks(current_[i].frame - base, manifest_.fps); };
        const auto audioTime = [&](std::size_t i) {
            return samplesToTicks((sound[i].unit - firstUnit) * kAacFrame);
        };
        std::size_t v = 0, a = 0;
        while (SUCCEEDED(hr) && (v < current_.size() || a < sound.size())) {
            winrt::com_ptr<IMFSample> sample;
            if (v < current_.size() && (a >= sound.size() || videoTime(v) <= audioTime(a))) {
                // Длительность до следующего кадра сохраняет пропуски номеров.
                const Ticks end = v + 1 < current_.size()
                                      ? videoTime(v + 1)
                                      : frameToTicks(current_[v].frame - base + 1, manifest_.fps);
                hr = makeSample(current_[v].data.data(), current_[v].data.size(), videoTime(v), end - videoTime(v),
                                sample);
                if (SUCCEEDED(hr)) hr = sample->SetUINT32(MFSampleExtension_CleanPoint, current_[v].key);
                if (SUCCEEDED(hr)) hr = writer.writeVideo(sample.get());
                ++v;
            } else {
                const Ticks end = samplesToTicks((sound[a].unit - firstUnit + 1) * kAacFrame);
                hr = makeSample(sound[a].data.data(), sound[a].data.size(), audioTime(a), end - audioTime(a), sample);
                if (SUCCEEDED(hr)) hr = sample->SetUINT32(MFSampleExtension_CleanPoint, TRUE);
                if (SUCCEEDED(hr)) hr = writer.writeAudio(sample.get());
                ++a;
            }
        }
        if (SUCCEEDED(hr)) hr = writer.finalize();
        return check(ErrorCode::MuxFailed, hr);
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
    std::uint64_t buffered_ = 0;
    mutable std::int64_t requested_ = -1;
    Error failed_;
    bool finished_ = false;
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
