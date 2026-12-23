#pragma once
// Обёртки над IMFSourceReader: чтение готовых MP4 для сборки, проверки и тестов.
#include <filesystem>

#include "../../core/video/image.h"
#include "mf_util.h"

namespace sk {

inline constexpr DWORD kVideoStream = static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM);
inline constexpr DWORD kAudioStream = static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM);

// Открыть файл со снятым выбором всех потоков.
HRESULT openSource(const std::filesystem::path& file, winrt::com_ptr<IMFSourceReader>& reader);
// Выбрать поток и получить его родной (сжатый) тип.
HRESULT selectNative(IMFSourceReader* reader, DWORD stream, winrt::com_ptr<IMFMediaType>& type);
// Следующий сэмпл потока; конец файла — S_OK с пустым sample. flags накапливаются.
HRESULT readNext(IMFSourceReader* reader, DWORD stream, winrt::com_ptr<IMFSample>& sample, LONGLONG& time,
                 DWORD* flags = nullptr);
HRESULT mediaDuration(IMFSourceReader* reader, Ticks& duration);
HRESULT seekTo(IMFSourceReader* reader, Ticks at);

class VideoDecode {
public:
    HRESULT open(const std::filesystem::path& file);
    HRESULT seek(Ticks at) { return seekTo(reader_.get(), at); }
    // S_FALSE — кадры кончились.
    HRESULT next(Image& image, Ticks& time);

private:
    winrt::com_ptr<IMFSourceReader> reader_;
    winrt::com_ptr<IMFMediaType> type_;
};

class AudioDecode {
public:
    HRESULT open(const std::filesystem::path& file);
    HRESULT seek(Ticks at) { return seekTo(reader_.get(), at); }
    // Дописывает стерео float в out; S_FALSE — звук кончился.
    HRESULT next(std::vector<float>& out, Ticks& time);

private:
    winrt::com_ptr<IMFSourceReader> reader_;
    bool floating_ = true;
};

}  // namespace sk
