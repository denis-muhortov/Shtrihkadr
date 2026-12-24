#include "mp4_writer.h"

namespace sk {
namespace {

// profile_idc идёт сразу за заголовком SPS (NAL 7).
UINT32 spsProfile(const std::vector<std::uint8_t>& sets) {
    for (std::size_t i = 0; i + 4 < sets.size(); ++i) {
        if (sets[i] == 0 && sets[i + 1] == 0 && sets[i + 2] == 1 && (sets[i + 3] & 0x1F) == 7) return sets[i + 4];
    }
    return 100;  // High
}

HRESULT addStream(IMFSinkWriter* writer, IMFMediaType* type, DWORD& index) {
    HRESULT hr = writer->AddStream(type, &index);
    // Одинаковый объект типа на входе и выходе: синк не подключает кодировщик.
    if (SUCCEEDED(hr)) hr = writer->SetInputMediaType(index, type, nullptr);
    return hr;
}

}  // namespace

HRESULT makeH264Type(const VideoFormat& format, winrt::com_ptr<IMFMediaType>& type) {
    HrChain chain;
    chain(::MFCreateMediaType(type.put()));
    if (FAILED(chain.hr)) return chain.hr;
    IMFMediaType* t = type.get();
    chain(t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video));
    chain(t->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264));
    chain(::MFSetAttributeSize(t, MF_MT_FRAME_SIZE, static_cast<UINT32>(format.frame.w),
                               static_cast<UINT32>(format.frame.h)));
    chain(::MFSetAttributeRatio(t, MF_MT_FRAME_RATE, static_cast<UINT32>(format.fps), 1));
    chain(::MFSetAttributeRatio(t, MF_MT_PIXEL_ASPECT_RATIO, 1, 1));
    chain(t->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive));
    chain(t->SetUINT32(MF_MT_AVG_BITRATE, static_cast<UINT32>(format.bitrate)));
    chain(t->SetUINT32(MF_MT_MPEG2_PROFILE, spsProfile(format.parameterSets)));
    chain(t->SetUINT32(MF_MT_VIDEO_PRIMARIES, MFVideoPrimaries_BT709));
    chain(t->SetUINT32(MF_MT_TRANSFER_FUNCTION, MFVideoTransFunc_709));
    chain(t->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709));
    chain(t->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235));
    // Без атрибута синк сам берёт SPS/PPS из потока, а пустой блок он принял бы за настоящий.
    if (!format.parameterSets.empty()) {
        chain(t->SetBlob(MF_MT_MPEG_SEQUENCE_HEADER, format.parameterSets.data(),
                         static_cast<UINT32>(format.parameterSets.size())));
    }
    return chain.hr;
}

HRESULT makeAacType(const AudioFormat& format, winrt::com_ptr<IMFMediaType>& type) {
    HrChain chain;
    chain(::MFCreateMediaType(type.put()));
    if (FAILED(chain.hr)) return chain.hr;
    IMFMediaType* t = type.get();
    chain(t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio));
    chain(t->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_AAC));
    chain(t->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16));
    chain(t->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, kAudioRate));
    chain(t->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, kAudioChannels));
    chain(t->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, static_cast<UINT32>(format.bitrate / 8)));
    chain(t->SetUINT32(MF_MT_AAC_PAYLOAD_TYPE, 0));
    chain(t->SetUINT32(MF_MT_AAC_AUDIO_PROFILE_LEVEL_INDICATION, 0x29));
    if (!format.userData.empty()) {
        chain(t->SetBlob(MF_MT_USER_DATA, format.userData.data(), static_cast<UINT32>(format.userData.size())));
    }
    return chain.hr;
}

HRESULT Mp4Writer::open(const std::filesystem::path& file, IMFMediaType* videoType, IMFMediaType* audioType) {
    winrt::com_ptr<IMFAttributes> attributes;
    winrt::com_ptr<IMFByteStream> bytes;
    file_ = winrt::make_self<FileStream>();
    HrChain chain;
    chain(file_->open(file));
    if (FAILED(chain.hr)) return chain.hr;
    chain(::MFCreateMFByteStreamOnStream(file_.get(), bytes.put()));
    if (FAILED(chain.hr)) return chain.hr;
    chain(::MFCreateAttributes(attributes.put(), 2));
    if (FAILED(chain.hr)) return chain.hr;
    // Контейнер задаётся явно: по потоку без имени его не определить.
    chain(attributes->SetGUID(MF_TRANSCODE_CONTAINERTYPE, MFTranscodeContainerType_MPEG4));
    chain(attributes->SetUINT32(MF_SINK_WRITER_DISABLE_THROTTLING, TRUE));
    if (FAILED(chain.hr)) return chain.hr;
    chain(::MFCreateSinkWriterFromURL(nullptr, bytes.get(), attributes.get(), writer_.put()));
    if (FAILED(chain.hr)) return chain.hr;
    chain(addStream(writer_.get(), videoType, video_));
    if (audioType && SUCCEEDED(chain.hr)) chain(addStream(writer_.get(), audioType, audio_));
    if (SUCCEEDED(chain.hr)) chain(writer_->BeginWriting());
    return chain.hr;
}

HRESULT Mp4Writer::finalize() {
    if (!writer_) return MF_E_INVALIDREQUEST;
    const HRESULT hr = writer_->Finalize();
    writer_ = nullptr;
    const HRESULT disk = file_->flush();  // точнее: Media Foundation об отказе диска не знает
    file_->close();
    return FAILED(disk) ? disk : hr;
}

void Mp4Writer::close() {
    if (writer_) (void)finalize();
    if (file_) file_->close();
}

HRESULT Mp4Writer::write(DWORD index, IMFSample* sample) {
    const HRESULT disk = file_->error();
    return FAILED(disk) ? disk : writer_->WriteSample(index, sample);
}

}  // namespace sk
