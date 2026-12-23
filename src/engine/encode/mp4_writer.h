#pragma once
// MP4 из готовых H.264 и AAC без перекодирования: общий для фрагментов и сборки.
#include <filesystem>

#include "mf_util.h"

namespace sk {

HRESULT makeH264Type(const VideoFormat& format, winrt::com_ptr<IMFMediaType>& type);
HRESULT makeAacType(const AudioFormat& format, winrt::com_ptr<IMFMediaType>& type);

class Mp4Writer {
public:
    // audioType == nullptr — файл без звуковой дорожки.
    HRESULT open(const std::filesystem::path& file, IMFMediaType* videoType, IMFMediaType* audioType);
    HRESULT writeVideo(IMFSample* sample) { return writer_->WriteSample(video_, sample); }
    HRESULT writeAudio(IMFSample* sample) { return writer_->WriteSample(audio_, sample); }
    // Без успешного finalize файл непригоден. Закрывает и освобождает файл.
    HRESULT finalize();
    void close() { writer_ = nullptr; }

private:
    winrt::com_ptr<IMFSinkWriter> writer_;
    DWORD video_ = 0;
    DWORD audio_ = 0;
};

}  // namespace sk
