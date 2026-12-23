#include <cstdlib>

#include "media_reader.h"
#include "source_reader.h"

namespace sk {

Result<MediaInfo> readMediaInfo(const std::filesystem::path& file) {
    return guarded(ErrorCode::Corrupted, [&]() -> Result<MediaInfo> {
        MfEnv env;
        if (env.error()) return env.error();
        winrt::com_ptr<IMFSourceReader> reader;
        HRESULT hr = openSource(file, reader);
        if (FAILED(hr)) return mfError(ErrorCode::Corrupted, hr);

        MediaInfo info;
        winrt::com_ptr<IMFMediaType> type;
        if (SUCCEEDED(selectNative(reader.get(), kVideoStream, type))) {
            UINT32 w = 0, h = 0;
            hr = ::MFGetAttributeSize(type.get(), MF_MT_FRAME_SIZE, &w, &h);
            if (FAILED(hr)) return mfError(ErrorCode::Corrupted, hr);
            info.hasVideo = true;
            info.frame = SizeI{static_cast<int>(w), static_cast<int>(h)};
        }
        info.hasAudio = SUCCEEDED(selectNative(reader.get(), kAudioStream, type));
        hr = mediaDuration(reader.get(), info.duration);
        if (FAILED(hr)) return mfError(ErrorCode::Corrupted, hr);
        return info;
    });
}

Result<Image> readFrameAt(const std::filesystem::path& file, Ticks at) {
    return guarded(ErrorCode::Corrupted, [&]() -> Result<Image> {
        MfEnv env;
        if (env.error()) return env.error();
        VideoDecode decode;
        HRESULT hr = decode.open(file);
        if (SUCCEEDED(hr) && at > 0) hr = decode.seek(at);
        if (FAILED(hr)) return mfError(ErrorCode::Corrupted, hr);

        Image best;
        Ticks bestDistance = 0;
        for (;;) {
            Image image;
            Ticks time = 0;
            hr = decode.next(image, time);
            if (FAILED(hr)) return mfError(ErrorCode::Corrupted, hr);
            if (hr == S_FALSE) break;
            const Ticks distance = std::llabs(time - at);
            if (best.empty() || distance < bestDistance) {
                best = std::move(image);
                bestDistance = distance;
            }
            if (time >= at) break;
        }
        if (best.empty()) return Error{ErrorCode::Corrupted};
        return best;
    });
}

Error readAllFrames(const std::filesystem::path& file, const std::function<bool(const Image&, Ticks)>& visit) {
    return guarded(ErrorCode::Corrupted, [&]() -> Error {
        MfEnv env;
        if (env.error()) return env.error();
        VideoDecode decode;
        HRESULT hr = decode.open(file);
        while (SUCCEEDED(hr)) {
            Image image;
            Ticks time = 0;
            hr = decode.next(image, time);
            if (hr != S_OK || !visit(image, time)) break;
        }
        return check(ErrorCode::Corrupted, hr);
    });
}

Result<std::vector<float>> readAudio(const std::filesystem::path& file) {
    return guarded(ErrorCode::Corrupted, [&]() -> Result<std::vector<float>> {
        MfEnv env;
        if (env.error()) return env.error();
        AudioDecode decode;
        HRESULT hr = decode.open(file);
        std::vector<float> samples;
        while (SUCCEEDED(hr)) {
            Ticks time = 0;
            hr = decode.next(samples, time);
            if (hr != S_OK) break;
        }
        if (FAILED(hr)) return mfError(ErrorCode::Corrupted, hr);
        return samples;
    });
}

}  // namespace sk
