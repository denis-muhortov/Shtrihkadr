#include "encoders.h"
#include "mf_util.h"

#include <wmcodecdsp.h>

#include <algorithm>
#include <memory>

namespace sk {
namespace {

constexpr std::size_t kMaxChunk = kAudioRate / 2;  // кадров PCM в одном входном сэмпле
constexpr DWORD kMinOutputBytes = 8192;
constexpr int kMaxOutputsPerCall = 4096;

// Кодировщик Microsoft принимает только четыре скорости.
UINT32 aacBytesPerSecond(int bitrate) {
    UINT32 best = 12'000;
    for (const UINT32 rate : {16'000u, 20'000u, 24'000u}) {
        if (static_cast<int>(rate) * 8 <= bitrate) best = rate;
    }
    return best;
}

HRESULT audioType(REFGUID subtype, winrt::com_ptr<IMFMediaType>& type) {
    HrChain chain;
    chain(::MFCreateMediaType(type.put()));
    if (FAILED(chain.hr)) return chain.hr;
    chain(type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio));
    chain(type->SetGUID(MF_MT_SUBTYPE, subtype));
    chain(type->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16));
    chain(type->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, kAudioRate));
    chain(type->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, kAudioChannels));
    return chain.hr;
}

class AacEncoder final : public AudioEncoder {
public:
    Error open(int bitrate) {
        if (env_.error()) return env_.error();
        HRESULT hr = ::CoCreateInstance(CLSID_AACMFTEncoder, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IMFTransform),
                                        mft_.put_void());
        if (FAILED(hr)) return mfError(ErrorCode::EncoderUnavailable, hr);

        const UINT32 bytes = aacBytesPerSecond(bitrate);
        winrt::com_ptr<IMFMediaType> output, input;
        HrChain chain;
        chain(audioType(MFAudioFormat_AAC, output));
        chain(audioType(MFAudioFormat_PCM, input));
        if (FAILED(chain.hr)) return mfError(ErrorCode::EncoderUnavailable, chain.hr);
        chain(output->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, bytes));
        chain(output->SetUINT32(MF_MT_AAC_PAYLOAD_TYPE, 0));
        chain(output->SetUINT32(MF_MT_AAC_AUDIO_PROFILE_LEVEL_INDICATION, 0x29));
        constexpr UINT32 align = kAudioChannels * sizeof(std::int16_t);
        chain(input->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, align));
        chain(input->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, kAudioRate * align));
        chain(mft_->SetOutputType(0, output.get(), 0));
        chain(mft_->SetInputType(0, input.get(), 0));
        chain(mft_->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0));
        chain(mft_->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0));
        winrt::com_ptr<IMFMediaType> current;
        chain(mft_->GetOutputCurrentType(0, current.put()));
        if (FAILED(chain.hr)) return mfError(ErrorCode::EncoderUnavailable, chain.hr);
        format_.bitrate = static_cast<int>(bytes * 8);
        format_.userData = blobAttribute(current.get(), MF_MT_USER_DATA);
        return {};
    }

    Error encode(const std::int16_t* stereo, std::size_t frames, std::vector<AudioPacket>& out) override {
        return guarded(ErrorCode::EncoderFailed, [&]() -> Error {
            if (failed_) return failed_;
            if (drained_ || (!stereo && frames)) return Error{ErrorCode::InvalidArgument};
            while (frames) {
                const std::size_t take = (std::min)(frames, kMaxChunk);
                if (Error error = submit(stereo, take, out)) return failed_ = error;
                stereo += take * kAudioChannels;
                frames -= take;
            }
            return Error{};
        });
    }

    Error drain(std::vector<AudioPacket>& out) override {
        return guarded(ErrorCode::EncoderFailed, [&]() -> Error {
            if (failed_) return failed_;
            if (drained_) return Error{};
            drained_ = true;
            HRESULT hr = mft_->ProcessMessage(MFT_MESSAGE_NOTIFY_END_OF_STREAM, 0);
            if (SUCCEEDED(hr)) hr = mft_->ProcessMessage(MFT_MESSAGE_COMMAND_DRAIN, 0);
            if (FAILED(hr)) return failed_ = mfError(ErrorCode::EncoderFailed, hr);
            return failed_ = pull(out);
        });
    }

    AudioFormat format() const override { return format_; }

private:
    Error submit(const std::int16_t* stereo, std::size_t frames, std::vector<AudioPacket>& out) {
        const Ticks time = samplesToTicks(fed_);
        fed_ += static_cast<std::int64_t>(frames);
        winrt::com_ptr<IMFSample> sample;
        HRESULT hr = makeSample(reinterpret_cast<const std::uint8_t*>(stereo),
                                frames * kAudioChannels * sizeof(std::int16_t), time,
                                samplesToTicks(fed_) - time, sample);
        if (SUCCEEDED(hr)) hr = mft_->ProcessInput(0, sample.get(), 0);
        if (hr == MF_E_NOTACCEPTING) {
            if (Error error = pull(out)) return error;
            hr = mft_->ProcessInput(0, sample.get(), 0);
        }
        if (FAILED(hr)) return mfError(ErrorCode::EncoderFailed, hr);
        return pull(out);
    }

    Error pull(std::vector<AudioPacket>& out) {
        for (int i = 0; i < kMaxOutputsPerCall; ++i) {
            winrt::com_ptr<IMFSample> sample;
            HRESULT hr = processOutput(mft_.get(), 0, kMinOutputBytes, sample);
            if (hr == MF_E_TRANSFORM_NEED_MORE_INPUT) return {};
            if (hr == MF_E_TRANSFORM_STREAM_CHANGE) {
                hr = renegotiateOutput(mft_.get(), 0, MFAudioFormat_AAC);
                if (FAILED(hr)) return mfError(ErrorCode::EncoderFailed, hr);
                continue;
            }
            if (FAILED(hr)) return mfError(ErrorCode::EncoderFailed, hr);
            if (!sample) return {};
            AudioPacket packet;
            hr = sampleBytes(sample.get(), packet.data);
            if (FAILED(hr)) return mfError(ErrorCode::EncoderFailed, hr);
            if (packet.data.empty()) continue;
            packet.unit = units_++;
            out.push_back(std::move(packet));
        }
        return mfError(ErrorCode::EncoderFailed, HRESULT_FROM_WIN32(ERROR_TIMEOUT));
    }

    MfEnv env_;  // объявлен первым: разрушается после MFT
    winrt::com_ptr<IMFTransform> mft_;
    AudioFormat format_;
    Error failed_;
    std::int64_t fed_ = 0;
    std::int64_t units_ = 0;
    bool drained_ = false;
};

}  // namespace

Result<std::unique_ptr<AudioEncoder>> AudioEncoder::create(int bitrate) {
    return guarded(ErrorCode::EncoderUnavailable, [&]() -> Result<std::unique_ptr<AudioEncoder>> {
        auto encoder = std::make_unique<AacEncoder>();
        if (Error error = encoder->open(bitrate)) return error;
        return std::unique_ptr<AudioEncoder>(std::move(encoder));
    });
}

}  // namespace sk
