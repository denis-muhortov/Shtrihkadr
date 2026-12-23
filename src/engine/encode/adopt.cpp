// Фрагмент, закрытый до записи списка: процесс прервали между этими шагами либо кончилось место.
#include <algorithm>
#include <system_error>

#include "../../core/base/text.h"
#include "segments.h"
#include "source_reader.h"

namespace sk {
namespace {

// Число сэмплов потока, 0 — потока нет. Отрицательное — фрагмент не дочитывается. Читатель каждый раз
// свой: выбранный после конца файла поток уже ничего не отдаёт.
std::int64_t countSamples(const std::filesystem::path& file, DWORD stream) {
    winrt::com_ptr<IMFSourceReader> reader;
    winrt::com_ptr<IMFMediaType> type;
    if (FAILED(openSource(file, reader))) return -1;
    if (FAILED(selectNative(reader.get(), stream, type))) return 0;
    std::int64_t count = 0;
    for (;;) {
        winrt::com_ptr<IMFSample> sample;
        LONGLONG time = 0;
        if (FAILED(readNext(reader.get(), stream, sample, time))) return -1;
        if (!sample) return count;
        ++count;
    }
}

std::optional<SegmentInfo> inspectSegment(const std::filesystem::path& file, SizeI frame) {
    std::error_code ec;
    SegmentInfo info;
    info.bytes = std::filesystem::file_size(file, ec);
    if (ec || info.bytes == 0) return std::nullopt;
    winrt::com_ptr<IMFSourceReader> reader;
    winrt::com_ptr<IMFMediaType> video;
    if (FAILED(openSource(file, reader)) || FAILED(selectNative(reader.get(), kVideoStream, video))) return std::nullopt;
    UINT32 w = 0, h = 0;
    if (FAILED(::MFGetAttributeSize(video.get(), MF_MT_FRAME_SIZE, &w, &h)) || static_cast<int>(w) != frame.w ||
        static_cast<int>(h) != frame.h) {
        return std::nullopt;
    }
    reader = nullptr;
    info.frameCount = countSamples(file, kVideoStream);
    info.audioUnitCount = countSamples(file, kAudioStream);
    if (info.frameCount <= 0 || info.audioUnitCount < 0) return std::nullopt;
    return info;
}

}  // namespace

int adoptUnlisted(const std::filesystem::path& folder, RecoveryManifest& manifest) {
    int adopted = 0;
    (void)guarded(ErrorCode::MuxFailed, [&]() -> Error {
        MfEnv env;
        if (env.error() || manifest.fps <= 0) return env.error();
        for (;;) {
            const int index = manifest.segments.empty() ? 1 : manifest.segments.back().index + 1;
            const std::string name = segmentFileName(index);
            auto info = inspectSegment(folder / toWide(name), manifest.frame);
            if (!info) return {};
            info->index = index;
            info->file = name;
            if (!manifest.segments.empty()) {
                const SegmentInfo& last = manifest.segments.back();
                info->firstAudioUnit = last.firstAudioUnit + last.audioUnitCount;
                // Звук непрерывен, а фрагмент начинается с первого блока не раньше кадра. Наименьший подходящий
                // кадр учитывает и пропущенные у стыка, но не сдвигает обычный стык.
                const std::int64_t bySound =
                    info->audioUnitCount > 0 && info->firstAudioUnit > 0
                        ? (info->firstAudioUnit - 1) * kAacFrame * manifest.fps / kAudioRate + 1
                        : 0;
                info->firstFrame = (std::max)(last.firstFrame + last.frameCount, bySound);
            }
            manifest.segments.push_back(std::move(*info));
            ++adopted;
        }
    });
    return adopted;
}

}  // namespace sk
