#include "source_reader.h"

#include <propidl.h>

#include <cstring>

#include "nv12_image.h"

namespace sk {
namespace {

// Защита от потока, который отдаёт одни разрывы без данных.
constexpr int kMaxEmptyReads = 4096;

HRESULT decodedType(IMFSourceReader* reader, DWORD stream, REFGUID major, REFGUID subtype) {
    winrt::com_ptr<IMFMediaType> type;
    HrChain chain;
    chain(::MFCreateMediaType(type.put()));
    if (FAILED(chain.hr)) return chain.hr;
    chain(type->SetGUID(MF_MT_MAJOR_TYPE, major));
    chain(type->SetGUID(MF_MT_SUBTYPE, subtype));
    if (major == MFMediaType_Audio) {
        chain(type->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, kAudioRate));
        chain(type->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, kAudioChannels));
        const UINT32 bits = subtype == MFAudioFormat_Float ? 32 : 16;
        chain(type->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, bits));
        chain(type->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, bits / 8 * kAudioChannels));
        chain(type->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, bits / 8 * kAudioChannels * kAudioRate));
    }
    if (FAILED(chain.hr)) return chain.hr;
    return reader->SetCurrentMediaType(stream, nullptr, type.get());
}

}  // namespace

HRESULT openSource(const std::filesystem::path& file, winrt::com_ptr<IMFSourceReader>& reader) {
    reader = nullptr;
    HRESULT hr = ::MFCreateSourceReaderFromURL(file.c_str(), nullptr, reader.put());
    if (SUCCEEDED(hr)) {
        hr = reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
    }
    return hr;
}

HRESULT selectNative(IMFSourceReader* reader, DWORD stream, winrt::com_ptr<IMFMediaType>& type) {
    type = nullptr;
    HRESULT hr = reader->SetStreamSelection(stream, TRUE);
    if (SUCCEEDED(hr)) hr = reader->GetNativeMediaType(stream, 0, type.put());
    return hr;
}

HRESULT readNext(IMFSourceReader* reader, DWORD stream, winrt::com_ptr<IMFSample>& sample, LONGLONG& time,
                 DWORD* flags) {
    for (int i = 0; i < kMaxEmptyReads; ++i) {
        sample = nullptr;
        DWORD actual = 0, state = 0;
        const HRESULT hr = reader->ReadSample(stream, 0, &actual, &state, &time, sample.put());
        if (FAILED(hr)) return hr;
        if (flags) *flags |= state;
        if (state & MF_SOURCE_READERF_ERROR) return E_FAIL;
        if (sample || (state & MF_SOURCE_READERF_ENDOFSTREAM)) return S_OK;
    }
    return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
}

HRESULT mediaDuration(IMFSourceReader* reader, Ticks& duration) {
    PROPVARIANT value;
    ::PropVariantInit(&value);
    HRESULT hr = reader->GetPresentationAttribute(static_cast<DWORD>(MF_SOURCE_READER_MEDIASOURCE), MF_PD_DURATION,
                                                  &value);
    if (SUCCEEDED(hr) && value.vt != VT_UI8) hr = MF_E_INVALIDTYPE;
    if (SUCCEEDED(hr)) duration = static_cast<Ticks>(value.uhVal.QuadPart);
    ::PropVariantClear(&value);
    return hr;
}

HRESULT seekTo(IMFSourceReader* reader, Ticks at) {
    PROPVARIANT position;
    ::PropVariantInit(&position);
    position.vt = VT_I8;
    position.hVal.QuadPart = at;
    return reader->SetCurrentPosition(GUID_NULL, position);
}

HRESULT VideoDecode::open(const std::filesystem::path& file) {
    HRESULT hr = openSource(file, reader_);
    if (SUCCEEDED(hr)) hr = reader_->SetStreamSelection(kVideoStream, TRUE);
    // NV12 и своё преобразование в BGRA: матрица и диапазон не зависят от конвертера Windows.
    if (SUCCEEDED(hr)) hr = decodedType(reader_.get(), kVideoStream, MFMediaType_Video, MFVideoFormat_NV12);
    return hr;
}

HRESULT VideoDecode::next(Image& image, Ticks& time) {
    winrt::com_ptr<IMFSample> sample;
    LONGLONG stamp = 0;
    DWORD flags = 0;
    HRESULT hr = readNext(reader_.get(), kVideoStream, sample, stamp, &flags);
    if (FAILED(hr)) return hr;
    if (!sample) return S_FALSE;
    // Декодер уточняет размер буфера уже на первом кадре.
    if (!type_ || (flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED)) {
        type_ = nullptr;
        hr = reader_->GetCurrentMediaType(kVideoStream, type_.put());
        if (FAILED(hr)) return hr;
    }
    time = stamp;
    return nv12SampleToImage(sample.get(), type_.get(), image);
}

HRESULT AudioDecode::open(const std::filesystem::path& file) {
    HRESULT hr = openSource(file, reader_);
    if (SUCCEEDED(hr)) hr = reader_->SetStreamSelection(kAudioStream, TRUE);
    if (FAILED(hr)) return hr;
    floating_ = SUCCEEDED(decodedType(reader_.get(), kAudioStream, MFMediaType_Audio, MFAudioFormat_Float));
    if (!floating_) hr = decodedType(reader_.get(), kAudioStream, MFMediaType_Audio, MFAudioFormat_PCM);
    return hr;
}

HRESULT AudioDecode::next(std::vector<float>& out, Ticks& time) {
    winrt::com_ptr<IMFSample> sample;
    LONGLONG stamp = 0;
    HRESULT hr = readNext(reader_.get(), kAudioStream, sample, stamp);
    if (FAILED(hr)) return hr;
    if (!sample) return S_FALSE;
    time = stamp;
    std::vector<std::uint8_t> bytes;
    hr = sampleBytes(sample.get(), bytes);
    if (FAILED(hr)) return hr;
    const std::size_t old = out.size();
    if (floating_) {
        out.resize(old + bytes.size() / sizeof(float));
        if (out.size() > old) std::memcpy(out.data() + old, bytes.data(), (out.size() - old) * sizeof(float));
    } else {
        out.resize(old + bytes.size() / sizeof(std::int16_t));
        for (std::size_t i = old; i < out.size(); ++i) {
            std::int16_t value = 0;
            std::memcpy(&value, bytes.data() + (i - old) * sizeof(value), sizeof(value));
            out[i] = static_cast<float>(value) / 32768.0f;
        }
    }
    return S_OK;
}

}  // namespace sk
