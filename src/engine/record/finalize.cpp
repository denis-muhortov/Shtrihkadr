#include "finalize.h"

#include <algorithm>
#include <system_error>

#include "../../core/base/text.h"
#include "../../core/files/naming.h"
#include "../encode/media_reader.h"
#include "../encode/segments.h"
#include "../platform/clock.h"
#include "../platform/journal.h"
#include "../platform/shell.h"
#include "../render/compositor.h"
#include "recorder_hooks.h"
#include "support.h"

namespace sk::record {
namespace {

constexpr std::uint64_t kAssemblyMargin = 4ull << 20;  // заголовки контейнера
constexpr SizeI kCoverLimit{640, 640};

std::uint64_t segmentBytes(const RecoveryManifest& manifest) {
    std::uint64_t total = 0;
    for (const auto& segment : manifest.segments) total += segment.bytes;
    return total;
}

void note(const std::filesystem::path& folder, RecoveryManifest& manifest, ManifestState state) {
    manifest.state = state;
    // Отметка состояния не должна отменять сборку: сами фрагменты от неё не зависят.
    if (const Error e = saveManifest(folder, manifest)) journalError("record.manifest", e);
}

Error moveToFreeName(const std::filesystem::path& from, const std::filesystem::path& folder,
                     const std::wstring& name, std::filesystem::path& out) {
    const ExistsFn exists = [](const std::filesystem::path& p) {
        std::error_code ec;
        return std::filesystem::exists(p, ec);
    };
    Error last{ErrorCode::FileExists, 0};
    for (int attempt = 0; attempt < 5; ++attempt) {
        const auto destination = uniquePath(folder, name, exists);
        if (destination.empty()) return last;
        last = moveFileNoReplace(from, destination);
        if (!last) {
            out = destination;
            return {};
        }
        if (last.code != ErrorCode::FileExists) return last;
    }
    return last;
}

Error build(FinalizeJob& job, const std::filesystem::path& temporary, RecordResult& result) {
    if (job.manifest.segments.empty()) return Error{ErrorCode::Corrupted, 0};
    if (const auto& hook = recorderHooks().beforeAssemble) {
        if (const Error e = hook()) return e;
    }
    std::error_code ec;
    std::filesystem::create_directories(job.scratch, ec);
    if (ec) return Error{ErrorCode::FolderUnavailable, ec.value()};
    const auto free = diskFree(job.scratch);
    if (!free) return Error{ErrorCode::FolderUnavailable, 0};
    if (*free < segmentBytes(job.manifest) + kAssemblyMargin) return Error{ErrorCode::DiskFull, 0};

    note(job.folder.path(), job.manifest, ManifestState::Assembling);
    std::filesystem::remove(temporary, ec);
    const auto report = assemble(job.folder.path(), job.manifest, temporary, job.progress);
    if (!report) return report.error();
    if (const Error e = verifyMp4(temporary, report->duration, job.manifest.frame)) return e;
    result.duration = report->duration;
    result.bytes = report->bytes;
    result.partial = report->partial;

    std::filesystem::create_directories(job.target, ec);
    if (ec) return Error{ErrorCode::FolderUnavailable, ec.value()};
    const std::wstring name = job.manifest.outputName.empty()
                                  ? defaultFileName(MediaKind::Video, localDateTime())
                                  : toWide(job.manifest.outputName);
    return moveToFreeName(temporary, job.target, name, result.file);
}

void loadCover(RecordResult& result) {
    const auto frame = readFrameAt(result.file, std::min<Ticks>(result.duration / 2, kTicksPerSecond));
    // Без обложки ролик остаётся сохранённым.
    if (frame) result.cover = downscale(frame.value(), kCoverLimit);
}

}  // namespace

void noteSaved(RecordResult& result, const RecoveryManifest& manifest) {
    result.savedFragments = static_cast<int>(manifest.segments.size());
    result.savedDuration = manifest.duration();
}

RecordResult finalizeSession(FinalizeJob job) noexcept {
    RecordResult result;
    std::filesystem::path temporary;
    result.error = guarded(ErrorCode::MuxFailed, [&]() -> Error {
        result.fragments = job.folder.path();
        noteSaved(result, job.manifest);
        result.frame = job.manifest.frame;
        result.duration = job.manifest.duration();
        temporary = job.scratch / pathFromUtf8("assembly-" + job.folder.id() + ".tmp.mp4");
        return build(job, temporary, result);
    });
    try {
        if (result.error) {
            journalError("record.assemble", result.error);
            std::error_code ec;
            std::filesystem::remove(temporary, ec);
            note(job.folder.path(), job.manifest, ManifestState::Failed);
            result.file.clear();
            return result;
        }
        (void)guarded(ErrorCode::FileFailed, [&]() -> Error {
            loadCover(result);
            return {};
        });
        if (result.partial) {
            // Часть фрагментов не вошла: причина может быть временной, поэтому сеанс остаётся в списке
            // незавершённых и сборку можно повторить.
            note(job.folder.path(), job.manifest, ManifestState::Failed);
            journal("record.saved", "partial");
            return result;
        }
        note(job.folder.path(), job.manifest, ManifestState::Done);
        job.folder.remove();
        result.fragments.clear();
        result.savedFragments = 0;
        result.savedDuration = 0;
        journal("record.saved");
    } catch (...) {
        // Уборка после переноса не меняет исход: файл уже на месте.
    }
    return result;
}

}  // namespace sk::record
