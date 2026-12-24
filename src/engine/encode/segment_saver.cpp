#include "segment_saver.h"

#include <string>
#include <utility>

#include "../../core/base/text.h"
#include "../platform/clock.h"
#include "../platform/journal.h"
#include "../platform/thread_priority.h"
#include "mp4_writer.h"

namespace sk {
namespace {

constexpr Ticks kSlowSave = kTicksPerSecond;   // запись фрагмента дольше этого видна в журнале
constexpr Ticks kSlowPush = 50 * kTicksPerMs;  // ожидание очереди: кодирование в это время стоит

Error writeFile(const std::filesystem::path& file, const SegmentJob& job, const AudioFormat& audio, int fps) {
    winrt::com_ptr<IMFMediaType> videoType, audioType;
    HRESULT hr = makeH264Type(job.format, videoType);
    if (SUCCEEDED(hr) && !job.sound.empty()) hr = makeAacType(audio, audioType);
    Mp4Writer writer;
    if (SUCCEEDED(hr)) hr = writer.open(file, videoType.get(), audioType.get());

    const std::int64_t base = job.video.front().frame;
    const auto videoTime = [&](std::size_t i) { return frameToTicks(job.video[i].frame - base, fps); };
    const auto audioTime = [&](std::size_t i) {
        return samplesToTicks((job.sound[i].unit - job.info.firstAudioUnit) * kAacFrame);
    };
    std::size_t v = 0, a = 0;
    while (SUCCEEDED(hr) && (v < job.video.size() || a < job.sound.size())) {
        winrt::com_ptr<IMFSample> sample;
        if (v < job.video.size() && (a >= job.sound.size() || videoTime(v) <= audioTime(a))) {
            // Длительность до следующего кадра сохраняет пропуски номеров.
            const Ticks end = v + 1 < job.video.size()
                                  ? videoTime(v + 1)
                                  : frameToTicks(job.video[v].frame - base + 1, fps);
            hr = makeSample(job.video[v].data.data(), job.video[v].data.size(), videoTime(v), end - videoTime(v),
                            sample);
            if (SUCCEEDED(hr)) hr = sample->SetUINT32(MFSampleExtension_CleanPoint, job.video[v].key);
            if (SUCCEEDED(hr)) hr = writer.writeVideo(sample.get());
            ++v;
        } else {
            const Ticks end = samplesToTicks((job.sound[a].unit - job.info.firstAudioUnit + 1) * kAacFrame);
            hr = makeSample(job.sound[a].data.data(), job.sound[a].data.size(), audioTime(a), end - audioTime(a), sample);
            if (SUCCEEDED(hr)) hr = sample->SetUINT32(MFSampleExtension_CleanPoint, TRUE);
            if (SUCCEEDED(hr)) hr = writer.writeAudio(sample.get());
            ++a;
        }
    }
    if (SUCCEEDED(hr)) hr = writer.finalize();
    return check(ErrorCode::MuxFailed, hr);
}

}  // namespace

SegmentSaver::SegmentSaver(std::filesystem::path folder, RecoveryManifest manifest, AudioFormat audio)
    : folder_(std::move(folder)), audio_(std::move(audio)), manifest_(std::move(manifest)) {
    for (const SegmentInfo& s : manifest_.segments) saved_ += s.bytes;
}

SegmentSaver::~SegmentSaver() {
    {
        const std::lock_guard lock(mutex_);
        closing_ = abandoned_ = true;
    }
    changed_.notify_all();
    if (thread_.joinable()) thread_.join();
}

Error SegmentSaver::start() {
    return guarded(ErrorCode::MuxFailed, [&]() -> Error {
        thread_ = std::thread([this] { run(); });
        return {};
    });
}

Error SegmentSaver::push(SegmentJob job) {
    auto next = std::make_unique<SegmentJob>(std::move(job));
    const Ticks began = now();
    {
        std::unique_lock lock(mutex_);
        changed_.wait(lock, [this] { return error_ || closing_ || waiting_.size() < kMaxWaiting; });
        if (error_) return error_;
        if (closing_) return Error{ErrorCode::InvalidArgument};
        const std::uint64_t bytes = next->bytes;
        waiting_.push_back(std::move(next));
        pending_ += bytes;
    }
    changed_.notify_all();
    const Ticks spent = now() - began;
    if (spent > kSlowPush) journal("record.stall", "ms=" + std::to_string(spent / kTicksPerMs));
    return {};
}

Error SegmentSaver::finish() {
    {
        const std::lock_guard lock(mutex_);
        closing_ = true;
    }
    changed_.notify_all();
    if (thread_.joinable()) thread_.join();
    return error();
}

Error SegmentSaver::error() const {
    const std::lock_guard lock(mutex_);
    return error_;
}

std::uint64_t SegmentSaver::bytes() const {
    const std::lock_guard lock(mutex_);
    return saved_ + pending_;
}

RecoveryManifest SegmentSaver::manifest() const {
    const std::lock_guard lock(mutex_);
    return manifest_;
}

void SegmentSaver::run() {
    const ThreadPriority priority;
    for (;;) {
        std::unique_ptr<SegmentJob> job;
        {
            std::unique_lock lock(mutex_);
            changed_.wait(lock, [this] { return closing_ || !waiting_.empty(); });
            if (abandoned_ || waiting_.empty()) return;
            job = std::move(waiting_.front());
            waiting_.pop_front();
        }
        changed_.notify_all();
        const Ticks began = now();
        const Error error = guarded(ErrorCode::MuxFailed, [&]() -> Error { return save(*job); });
        const Ticks spent = now() - began;
        if (spent > kSlowSave) journal("record.flush", "ms=" + std::to_string(spent / kTicksPerMs));
        const std::lock_guard lock(mutex_);
        pending_ -= job->bytes;
        if (!error) continue;
        // Дальше не пишем: без этого фрагмента следующие оставили бы в ролике незаметную дыру.
        error_ = error;
        waiting_.clear();
        pending_ = 0;
        changed_.notify_all();
        return;
    }
}

Error SegmentSaver::save(SegmentJob& job) {
    RecoveryManifest next = manifest();
    const std::filesystem::path file = folder_ / toWide(job.info.file);
    Error error = writeFile(file, job, audio_, next.fps);
    std::error_code ec;
    if (!error) {
        job.info.bytes = std::filesystem::file_size(file, ec);
        if (ec || job.info.bytes == 0) error = Error{ErrorCode::MuxFailed, ec.value()};
    }
    if (error) {
        std::filesystem::remove(file, ec);
        return error;
    }
    const std::uint64_t bytes = job.info.bytes;
    next.segments.push_back(std::move(job.info));
    error = saveManifest(folder_, next);
    // Файл уже закрыт: даже без записи в списке его найдёт восстановление.
    const std::lock_guard lock(mutex_);
    manifest_ = std::move(next);
    saved_ += bytes;
    pending_ -= std::exchange(job.bytes, 0);  // разом: иначе фрагмент на миг считался бы дважды
    return error;
}

}  // namespace sk
