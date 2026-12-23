// Проверки до отсчёта. Выполняются в потоке вызывающего и не оставляют следов на диске.
#include <system_error>

#include "../audio/audio_devices.h"
#include "../platform/shell.h"
#include "recorder_hooks.h"
#include "recorder_impl.h"
#include "support.h"

namespace sk::record {
namespace {

constexpr int kFirstFrameWaitMs = 3000;

Error checkSource(const RecordRequest& request, GeometryKey& geometry) {
    if (!FrameSource::supported()) return Error{ErrorCode::NotSupported};
    auto device = GraphicsDevice::create();
    if (!device) return device.error();
    const auto frame = captureOnce(device.value(), request.target, kFirstFrameWaitMs);
    if (!frame) return frame.error();
    geometry = frame->geometry;
    return {};
}

// Пробная запись может создать папку; после проверки созданное убирается (только пустое).
Error checkFolder(const std::filesystem::path& folder) {
    const auto existing = existingAncestor(folder);
    const Error error = probeFolder(folder);
    std::error_code ec;
    for (auto path = folder; !path.empty() && path != existing && path != path.parent_path();
         path = path.parent_path()) {
        std::filesystem::remove(path, ec);
    }
    return error;
}

Error checkChannel(AudioFlow flow, const std::string& device) {
    return guarded(ErrorCode::AudioFailed, [&]() -> Error {
        if (flow == AudioFlow::Input && microphoneAccess() == MicrophoneAccess::Denied) {
            return Error{ErrorCode::AudioAccessDenied};
        }
        const auto capture = AudioCapture::start(flow, device, std::make_shared<AudioLane>(), [](Error) {});
        return capture ? Error{} : capture.error();
    });
}

}  // namespace

Recorder::Readiness RecorderImpl::check(const RecordRequest& request) {
    Readiness ready;
    const ComScope com;
    ready.error = guarded(ErrorCode::CaptureFailed, [&]() -> Error {
        const MediaFoundationScope media;
        if (media.error()) return media.error();
        GeometryKey geometry;
        if (const Error e = checkSource(request, geometry)) return e;
        if (!framePermitted(request.masks, geometry)) return Error{ErrorCode::MaskGeometryChanged};
        ready.output = computeOutput(geometry.size, request.video.size);
        const EncodeProfile profile = encodeProfile(ready.output.frame, request.video);
        if (const Error e = checkFolder(request.folder)) return e;
        const auto free = diskFree(existingAncestor(request.folder));
        if (!free) return Error{ErrorCode::FolderUnavailable};
        ready.disk = forecastDisk(*free, 0, diskBudget(profile));
        if (ready.disk.state == DiskState::Critical) return Error{ErrorCode::DiskFull};
        const auto encoder = cachedEncoderCheck(profile, recorderHooks().encoder);
        if (!encoder) return encoder.error();
        ready.encoder = encoder.value();
        return {};
    });
    // Отказ канала не мешает начать без него.
    if (request.audio.speaker) ready.speaker = checkChannel(AudioFlow::Output, request.audio.outputDevice);
    if (request.audio.microphone) ready.microphone = checkChannel(AudioFlow::Input, request.audio.inputDevice);
    return ready;
}

}  // namespace sk::record
