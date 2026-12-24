#pragma once
// MP4 из готовых H.264 и AAC без перекодирования: общий для фрагментов и сборки.
#include <filesystem>

#include "file_stream.h"
#include "mf_util.h"

namespace sk {

HRESULT makeH264Type(const VideoFormat& format, winrt::com_ptr<IMFMediaType>& type);
HRESULT makeAacType(const AudioFormat& format, winrt::com_ptr<IMFMediaType>& type);

class Mp4Writer {
public:
    Mp4Writer() = default;
    ~Mp4Writer() { close(); }
    Mp4Writer(const Mp4Writer&) = delete;
    Mp4Writer& operator=(const Mp4Writer&) = delete;

    // audioType == nullptr — файл без звуковой дорожки.
    HRESULT open(const std::filesystem::path& file, IMFMediaType* videoType, IMFMediaType* audioType);
    // Отказ диска виден здесь же: дописывать длинный ролик впустую незачем.
    HRESULT writeVideo(IMFSample* sample) { return write(video_, sample); }
    HRESULT writeAudio(IMFSample* sample) { return write(audio_, sample); }
    // Без успешного finalize файл непригоден. Закрывает и освобождает файл.
    HRESULT finalize();
    // Бросить недописанный файл. Простое освобождение не закрывает синк, и файл остался бы занят:
    // его нельзя было бы ни удалить, ни переписать.
    void close();

private:
    HRESULT write(DWORD index, IMFSample* sample);

    winrt::com_ptr<FileStream> file_;
    winrt::com_ptr<IMFSinkWriter> writer_;
    DWORD video_ = 0;
    DWORD audio_ = 0;
};

}  // namespace sk
