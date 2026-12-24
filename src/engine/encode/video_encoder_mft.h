#pragma once
// Внутренний класс H.264-кодировщика поверх IMFTransform.
#include <deque>
#include <memory>

#include "../../core/video/candidate_memory.h"
#include "encoders.h"
#include "mf_util.h"

#include <strmif.h>  // ICodecAPI

namespace sk {

// Сколько раз процесс активировал аппаратные кодировщики: по нему тест видит, что неподошедшие не открываются снова.
std::uint64_t hardwareActivations();
// Есть ли кого открыть для такого профиля: кандидаты, которых ещё не проверяли или отказавшие на время.
bool hardwareLeft(const EncodeProfile& profile);

class H264Encoder final : public VideoEncoder {
public:
    H264Encoder(const EncodeProfile& profile, EncoderKind which);
    ~H264Encoder() override;
    Error open();

    Error encode(const Image& frame, std::int64_t number, bool forceKey, std::vector<VideoPacket>& out) override;
    Error drain(std::vector<VideoPacket>& out) override;
    VideoFormat format() const override { return format_; }
    EncoderKind kind() const override { return kind_; }
    EncoderIdentity identity() const override { return identity_; }
    void judge(const Error& why) override;

private:
    struct Submitted {
        Ticks time;
        std::int64_t number;
    };

    // Настройка (video_encoder_setup.cpp).
    Error openSoftware();
    Error openHardware();
    Error configure();
    void configureCodec();
    HRESULT setOutputType(UINT32 profileValue);
    HRESULT setInputType();
    void readIdentity();
    void release();

    // Подача и выдача (video_encoder_loop.cpp).
    Error makeInput(const Image& frame, std::int64_t number, winrt::com_ptr<IMFSample>& sample);
    void forceKeyFrame();
    Error submitSync(IMFSample* sample, std::vector<VideoPacket>& out);
    Error pullSync(std::vector<VideoPacket>& out);
    Error submitAsync(IMFSample* sample, std::vector<VideoPacket>& out);
    Error drainAsync(std::vector<VideoPacket>& out);
    Error pumpEvents(std::vector<VideoPacket>& out);
    Error takeOutput(std::vector<VideoPacket>& out, bool& more);
    Error collect(IMFSample* sample, std::vector<VideoPacket>& out);
    void readParameterSets();

    MfEnv env_;  // объявлен первым: разрушается после всех объектов MF
    EncodeProfile profile_;
    EncoderKind kind_;
    VideoFormat format_;
    EncoderIdentity identity_;
    CandidateId candidate_;  // только у аппаратного
    std::size_t candidateIndex_ = 0;
    winrt::com_ptr<IMFActivate> activate_;
    winrt::com_ptr<IMFTransform> mft_;
    winrt::com_ptr<ICodecAPI> codec_;
    winrt::com_ptr<IMFMediaEventGenerator> events_;
    std::deque<Submitted> submitted_;
    Error failed_;
    DWORD inputId_ = 0;
    DWORD outputId_ = 0;
    int stride_ = 0;
    int needInput_ = 0;
    bool drained_ = false;
    bool keyWarned_ = false;
    std::int64_t lastNumber_ = -1;
};

}  // namespace sk
