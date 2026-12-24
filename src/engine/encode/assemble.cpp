#include <algorithm>
#include <optional>
#include <string>

#include "../../core/base/text.h"
#include "mp4_writer.h"
#include "segments.h"
#include "source_reader.h"

namespace sk {
namespace {

struct Part {
    const SegmentInfo* info;
    std::filesystem::path path;
};
struct StreamTypes {
    winrt::com_ptr<IMFMediaType> video;
    winrt::com_ptr<IMFMediaType> audio;
    std::vector<std::uint8_t> parameterSets;
};

// Фрагмент на месте, цел по размеру, открывается и совместим с предыдущими (один кодировщик на сеанс).
bool probe(const Part& part, SizeI frame, StreamTypes& types) {
    std::error_code ec;
    const std::uint64_t size = std::filesystem::file_size(part.path, ec);
    if (ec || size == 0 || (part.info->bytes && size != part.info->bytes) || part.info->frameCount <= 0) return false;

    winrt::com_ptr<IMFSourceReader> reader;
    winrt::com_ptr<IMFMediaType> video, audio;
    if (FAILED(openSource(part.path, reader)) || FAILED(selectNative(reader.get(), kVideoStream, video))) return false;
    UINT32 w = 0, h = 0;
    if (FAILED(::MFGetAttributeSize(video.get(), MF_MT_FRAME_SIZE, &w, &h)) || static_cast<int>(w) != frame.w ||
        static_cast<int>(h) != frame.h) {
        return false;
    }
    auto sets = blobAttribute(video.get(), MF_MT_MPEG_SEQUENCE_HEADER);
    if (types.video && sets != types.parameterSets) return false;
    if (part.info->audioUnitCount > 0 && FAILED(selectNative(reader.get(), kAudioStream, audio))) return false;
    if (!types.video) {
        types.video = video;
        types.parameterSets = std::move(sets);
    }
    if (!types.audio) types.audio = audio;
    return true;
}

// Очередной сэмпл одного потока фрагмента и его место на общей шкале.
struct Track {
    DWORD stream = 0;
    winrt::com_ptr<IMFSample> sample;
    LONGLONG source = 0;
    std::optional<LONGLONG> origin;
    std::int64_t index = -1;  // порядковый номер кадра или AAC-блока внутри фрагмента
    std::int64_t count = 0;

    // Номер по времени: пропуски внутри фрагмента сохраняются.
    HRESULT advance(IMFSourceReader* reader, std::int64_t unitsPerSecondNum, std::int64_t unitSamples) {
        const HRESULT hr = readNext(reader, stream, sample, source);
        if (FAILED(hr) || !sample) return hr;
        if (!origin) origin = source;
        const std::int64_t delta = source - *origin;
        const std::int64_t scaled = delta * unitsPerSecondNum;
        const std::int64_t divisor = kTicksPerSecond * unitSamples;
        index = (std::max)(index + 1, (scaled + divisor / 2) / divisor);
        ++count;
        return S_OK;
    }
};

HRESULT retime(IMFSample* sample, Ticks time, Ticks duration) {
    // Без B-кадров время декодирования равно времени показа, а старое значение сломало бы шкалу.
    sample->DeleteItem(MFSampleExtension_DecodeTimestamp);
    HRESULT hr = sample->SetSampleTime(time);
    if (SUCCEEDED(hr)) hr = sample->SetSampleDuration(duration);
    return hr;
}

class Assembly {
public:
    Assembly(const RecoveryManifest& manifest, const std::function<void(float)>& progress)
        : manifest_(manifest), progress_(progress) {}

    // broken — номер непрочитавшегося фрагмента: сборку надо повторить без него и следующих.
    Error run(const std::vector<Part>& parts, const StreamTypes& types, const std::filesystem::path& output,
              std::optional<std::size_t>& broken) {
        broken.reset();
        base_ = parts.front().info->firstFrame;
        total_ = 0;
        for (const Part& part : parts) total_ += part.info->bytes;
        done_ = 0;
        HRESULT hr = writer_.open(output, types.video.get(), types.audio.get());
        if (FAILED(hr)) return mfError(ErrorCode::MuxFailed, hr);
        for (std::size_t i = 0; i < parts.size(); ++i) {
            bool readFailed = false;
            if (Error error = copy(parts[i], types.audio != nullptr, i + 1 == parts.size(), readFailed)) {
                writer_.close();
                if (readFailed) broken = i;
                return error;
            }
            done_ += parts[i].info->bytes;
            report(done_);
        }
        // Последний кадр ждал, пока станет известна его длительность.
        hr = flushHeld(heldTime_ + frameToTicks(1, manifest_.fps));
        if (SUCCEEDED(hr)) hr = writer_.finalize();
        writer_.close();
        return check(ErrorCode::MuxFailed, hr);
    }

    Ticks duration() const { return end_; }

private:
    Error copy(const Part& part, bool withAudio, bool last, bool& readFailed) {
        const SegmentInfo& info = *part.info;
        winrt::com_ptr<IMFSourceReader> reader;
        winrt::com_ptr<IMFMediaType> type;
        Track video, audio;
        video.stream = kVideoStream;
        audio.stream = kAudioStream;
        const bool sound = withAudio && info.audioUnitCount > 0;

        const auto nextVideo = [&] { return video.advance(reader.get(), manifest_.fps, 1); };
        const auto nextAudio = [&] { return audio.advance(reader.get(), kAudioRate, kAacFrame); };

        HRESULT hr = openSource(part.path, reader);
        if (SUCCEEDED(hr)) hr = selectNative(reader.get(), kVideoStream, type);
        if (SUCCEEDED(hr) && sound) hr = selectNative(reader.get(), kAudioStream, type);
        if (SUCCEEDED(hr)) hr = nextVideo();
        if (SUCCEEDED(hr) && sound) hr = nextAudio();

        std::uint64_t copied = 0;
        while (SUCCEEDED(hr) && (video.sample || audio.sample)) {
            const std::int64_t frame = info.firstFrame + video.index - base_;
            const Ticks videoTime = video.sample ? frameToTicks(frame, manifest_.fps) : 0;
            const std::int64_t unit = info.firstAudioUnit + audio.index;
            const Ticks audioStart =
                audio.sample ? samplesToTicks(unit * kAacFrame) - frameToTicks(base_, manifest_.fps) : 0;

            const bool takeVideo = video.sample && (!audio.sample || videoTime <= audioStart);
            Track& track = takeVideo ? video : audio;
            DWORD length = 0;
            track.sample->GetTotalLength(&length);
            copied += length;

            HRESULT written = S_OK;
            if (takeVideo) {
                written = flushHeld(videoTime);
                held_ = std::move(video.sample);
                heldTime_ = videoTime;
                if (SUCCEEDED(written)) hr = nextVideo();
            } else {
                // Кадры кончились раньше звука (отказ композитора перед стопом): лишний хвост сделал бы
                // файл длиннее видео, и проверка отвергала бы его при каждой попытке.
                const bool beyond = last && !video.sample && held_ &&
                                    audioStart >= heldTime_ + frameToTicks(1, manifest_.fps);
                if (audioStart >= 0 && !beyond) {
                    const Ticks finish =
                        samplesToTicks((unit + 1) * kAacFrame) - frameToTicks(base_, manifest_.fps);
                    written = retime(audio.sample.get(), audioStart, finish - audioStart);
                    if (SUCCEEDED(written)) written = writer_.writeAudio(audio.sample.get());
                }
                if (SUCCEEDED(written)) hr = nextAudio();
            }
            if (FAILED(written)) return mfError(ErrorCode::MuxFailed, written);
            report(done_ + (std::min)(copied, info.bytes));
        }
        // Меньше кадров, чем в списке, — фрагмент повреждён внутри.
        if (FAILED(hr) || video.count < info.frameCount) {
            readFailed = true;
            return mfError(ErrorCode::Corrupted, FAILED(hr) ? hr : MF_E_END_OF_STREAM);
        }
        return {};
    }

    HRESULT flushHeld(Ticks next) {
        if (!held_) return S_OK;
        HRESULT hr = retime(held_.get(), heldTime_, next - heldTime_);
        if (SUCCEEDED(hr)) hr = writer_.writeVideo(held_.get());
        held_ = nullptr;
        end_ = next;
        return hr;
    }

    void report(std::uint64_t bytes) {
        if (progress_ && total_) progress_(static_cast<float>(static_cast<double>(bytes) / static_cast<double>(total_)));
    }

    const RecoveryManifest& manifest_;
    const std::function<void(float)>& progress_;
    Mp4Writer writer_;
    winrt::com_ptr<IMFSample> held_;
    Ticks heldTime_ = 0;
    Ticks end_ = 0;
    std::int64_t base_ = 0;
    std::uint64_t total_ = 0;
    std::uint64_t done_ = 0;
};

// Удаляет недописанный результат на любом пути выхода, кроме успешного.
struct PartialOutput {
    std::filesystem::path path;
    bool keep = false;
    ~PartialOutput() {
        std::error_code ec;
        if (!keep) std::filesystem::remove(path, ec);
    }
};

}  // namespace

Result<AssembleReport> assemble(const std::filesystem::path& folder, const RecoveryManifest& manifest,
                                const std::filesystem::path& output, const std::function<void(float)>& progress) {
    return guarded(ErrorCode::MuxFailed, [&]() -> Result<AssembleReport> {
        MfEnv env;
        const MfPriority priority;
        if (env.error()) return env.error();
        std::error_code ec;
        if (std::filesystem::exists(output, ec)) return Error{ErrorCode::FileExists};
        if (ec) return Error{ErrorCode::FolderUnavailable, ec.value()};
        if (manifest.fps <= 0 || manifest.segments.empty()) return Error{ErrorCode::InvalidArgument};

        std::vector<Part> parts;
        StreamTypes types;
        for (const SegmentInfo& info : manifest.segments) {
            // Дыра в номерах — часть ролика пропала: берём только непрерывное начало.
            if (!parts.empty() && info.index != parts.back().info->index + 1) break;
            Part part{&info, folder / toWide(info.file)};
            if (!probe(part, manifest.frame, types)) break;
            parts.push_back(std::move(part));
        }

        PartialOutput guard{output};
        if (parts.empty()) return Error{ErrorCode::Corrupted};
        std::optional<Assembly> assembly;
        for (;;) {  // каждый повтор короче предыдущего
            std::optional<std::size_t> broken;
            assembly.emplace(manifest, progress);
            const Error error = assembly->run(parts, types, output, broken);
            if (!error) break;
            if (!broken || *broken == 0) return error;
            std::filesystem::remove(output, ec);
            parts.resize(*broken);
        }

        AssembleReport report;
        report.duration = assembly->duration();
        report.bytes = std::filesystem::file_size(output, ec);
        if (ec || report.bytes == 0) return Error{ErrorCode::MuxFailed, ec.value()};
        report.segmentsUsed = static_cast<int>(parts.size());
        report.partial = parts.size() != manifest.segments.size();
        guard.keep = true;
        return report;
    });
}

}  // namespace sk
