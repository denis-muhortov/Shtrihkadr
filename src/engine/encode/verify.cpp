#include <algorithm>
#include <cstdlib>

#include "media_reader.h"
#include "segments.h"
#include "source_reader.h"

namespace sk {
namespace {

constexpr Ticks kDurationTolerance = kTicksPerSecond / 4;
constexpr Ticks kPositionTolerance = kTicksPerSecond / 2;

Error failed(HRESULT hr) { return mfError(ErrorCode::VerifyFailed, hr); }

// Декодировать от позиции at до кадра не раньше неё.
Error videoAt(const std::filesystem::path& file, Ticks at, SizeI frame) {
    VideoDecode decode;
    HRESULT hr = decode.open(file);
    if (SUCCEEDED(hr) && at > 0) hr = decode.seek(at);
    if (FAILED(hr)) return failed(hr);
    Ticks last = -1;
    while (last < at) {
        Image image;
        Ticks time = 0;
        hr = decode.next(image, time);
        if (FAILED(hr)) return failed(hr);
        if (hr == S_FALSE) break;
        // Декодированный размер чётный, в отличие от объявленного в контейнере.
        if (image.size != SizeI{frame.w & ~1, frame.h & ~1}) return Error{ErrorCode::VerifyFailed};
        last = time;
    }
    if (last < 0 || last < at - kPositionTolerance) return Error{ErrorCode::VerifyFailed};
    return {};
}

// Переход по MP4 может встать раньше запрошенного (на опорный кадр видео), поэтому дочитываем.
Error audioAt(const std::filesystem::path& file, Ticks at) {
    AudioDecode decode;
    HRESULT hr = decode.open(file);
    if (SUCCEEDED(hr) && at > 0) hr = decode.seek(at);
    if (FAILED(hr)) return failed(hr);
    std::vector<float> samples;
    for (;;) {
        samples.clear();
        Ticks time = 0;
        hr = decode.next(samples, time);
        if (FAILED(hr)) return failed(hr);
        if (hr == S_FALSE) return Error{ErrorCode::VerifyFailed};
        if (!samples.empty() && time >= at - kPositionTolerance) return {};
    }
}

}  // namespace

Error verifyMp4(const std::filesystem::path& file, Ticks expectedDuration, SizeI frame) {
    return guarded(ErrorCode::VerifyFailed, [&]() -> Error {
        MfEnv env;
        const MfPriority priority;
        if (env.error()) return env.error();
        const auto info = readMediaInfo(file);
        if (!info) return Error{ErrorCode::VerifyFailed, info.error().native};
        if (!info->hasVideo || info->frame != frame ||
            std::llabs(info->duration - expectedDuration) > kDurationTolerance) {
            return Error{ErrorCode::VerifyFailed};
        }
        const Ticks end = info->duration;
        const Ticks lastVideo = (std::max<Ticks>)(0, end - kTicksPerSecond / 10);
        for (const Ticks at : {Ticks{0}, end / 2, lastVideo}) {
            if (Error error = videoAt(file, at, frame)) return error;
        }
        if (info->hasAudio) {
            const Ticks lastAudio = (std::max<Ticks>)(0, end - kPositionTolerance);
            for (const Ticks at : {Ticks{0}, end / 2, lastAudio}) {
                if (Error error = audioAt(file, at)) return error;
            }
        }
        return {};
    });
}

}  // namespace sk
