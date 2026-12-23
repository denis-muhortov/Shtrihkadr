#include "video_encoder_mft.h"

#include <codecapi.h>

#include <chrono>
#include <cstdlib>

#include "../../core/video/pixel_convert.h"
#include "../platform/journal.h"

namespace sk {
namespace {

// Предел ожидания события аппаратного кодировщика.
constexpr ULONGLONG kEventTimeoutMs = 3000;
// Защита от MFT, который бесконечно отдаёт выход или меняет формат.
constexpr int kMaxOutputsPerCall = 1024;

Error timedOut() { return mfError(ErrorCode::EncoderFailed, HRESULT_FROM_WIN32(ERROR_TIMEOUT)); }

// Событие обычно приходит за доли миллисекунды, а Sleep(1) без повышенной точности таймера длится до
// 16 мс: такая пауза на каждом кадре исказила бы замер и задержала кодирование.
void waitForEvent(std::chrono::steady_clock::time_point since) {
    if (std::chrono::steady_clock::now() - since < std::chrono::milliseconds(4)) ::SwitchToThread();
    else ::Sleep(1);
}

}  // namespace

Error H264Encoder::makeInput(const Image& frame, std::int64_t number, winrt::com_ptr<IMFSample>& sample) {
    const std::size_t stride = static_cast<std::size_t>(stride_);
    const std::size_t height = static_cast<std::size_t>(profile_.frame.h);
    const std::size_t length = stride * height * 3 / 2;
    // Запас до кратной 16 высоты: часть драйверов читает буфер блоками.
    const std::size_t capacity = stride * ((height + 15) / 16 * 16) * 3 / 2;

    winrt::com_ptr<IMFMediaBuffer> buffer;
    HRESULT hr = makeSample(static_cast<DWORD>(capacity), sample, buffer);
    if (FAILED(hr)) return mfError(ErrorCode::EncoderFailed, hr);
    {
        BufferLock lock(buffer.get());
        if (FAILED(lock.result())) return mfError(ErrorCode::EncoderFailed, lock.result());
        bgraToNv12(frame.bgra.data(), frame.stride(), profile_.frame, lock.data(), stride_,
                   lock.data() + stride * height, stride_);
    }
    const Ticks time = frameToTicks(number, profile_.fps);
    HrChain chain;
    chain(buffer->SetCurrentLength(static_cast<DWORD>(length)));
    chain(sample->SetSampleTime(time));
    chain(sample->SetSampleDuration(frameToTicks(number + 1, profile_.fps) - time));
    return check(ErrorCode::EncoderFailed, chain.hr);
}

Error H264Encoder::encode(const Image& frame, std::int64_t number, bool forceKey, std::vector<VideoPacket>& out) {
    return guarded(ErrorCode::EncoderFailed, [&]() -> Error {
        if (failed_) return failed_;
        if (frame.size != profile_.frame || frame.empty() || number <= lastNumber_) {
            return Error{ErrorCode::InvalidArgument};
        }
        winrt::com_ptr<IMFSample> sample;
        Error error = makeInput(frame, number, sample);
        if (error) return failed_ = error;
        if (forceKey) forceKeyFrame();
        lastNumber_ = number;
        submitted_.push_back({frameToTicks(number, profile_.fps), number});
        error = kind_ == EncoderKind::Software ? submitSync(sample.get(), out) : submitAsync(sample.get(), out);
        if (error) failed_ = error;
        return error;
    });
}

Error H264Encoder::drain(std::vector<VideoPacket>& out) {
    return guarded(ErrorCode::EncoderFailed, [&]() -> Error {
        if (failed_) return failed_;
        Error error;
        if (kind_ == EncoderKind::Software) {
            error = check(ErrorCode::EncoderFailed, mft_->ProcessMessage(MFT_MESSAGE_COMMAND_DRAIN, 0));
            if (!error) error = pullSync(out);
        } else {
            error = drainAsync(out);
        }
        submitted_.clear();
        if (error) failed_ = error;
        return error;
    });
}

void H264Encoder::forceKeyFrame() {
    HRESULT hr = E_NOINTERFACE;
    if (codec_) {
        VARIANT value{};
        value.vt = VT_UI4;
        value.ulVal = 1;
        const GUID key = CODECAPI_AVEncVideoForceKeyFrame;
        hr = codec_->SetValue(&key, &value);
    }
    if (FAILED(hr) && !keyWarned_) {
        keyWarned_ = true;
        journalError("encoder_force_key_failed", mfError(ErrorCode::EncoderFailed, hr));
    }
}

Error H264Encoder::submitSync(IMFSample* sample, std::vector<VideoPacket>& out) {
    HRESULT hr = mft_->ProcessInput(inputId_, sample, 0);
    if (hr == MF_E_NOTACCEPTING) {
        if (Error error = pullSync(out)) return error;
        hr = mft_->ProcessInput(inputId_, sample, 0);
    }
    if (FAILED(hr)) return mfError(ErrorCode::EncoderFailed, hr);
    return pullSync(out);
}

Error H264Encoder::pullSync(std::vector<VideoPacket>& out) {
    for (int i = 0; i < kMaxOutputsPerCall; ++i) {
        bool more = false;
        if (Error error = takeOutput(out, more)) return error;
        if (!more) return {};
    }
    return timedOut();
}

Error H264Encoder::takeOutput(std::vector<VideoPacket>& out, bool& more) {
    more = false;
    winrt::com_ptr<IMFSample> sample;
    const auto minBytes = static_cast<DWORD>(profile_.frame.w) * static_cast<DWORD>(profile_.frame.h) * 3 / 2;
    const HRESULT hr = processOutput(mft_.get(), outputId_, minBytes, sample);
    if (hr == MF_E_TRANSFORM_NEED_MORE_INPUT) return {};
    if (hr == MF_E_TRANSFORM_STREAM_CHANGE) {
        const HRESULT changed = renegotiateOutput(mft_.get(), outputId_, MFVideoFormat_H264);
        if (FAILED(changed)) return mfError(ErrorCode::EncoderFailed, changed);
        readParameterSets();
        more = true;
        return {};
    }
    if (FAILED(hr)) return mfError(ErrorCode::EncoderFailed, hr);
    if (!sample) return {};
    more = true;
    return collect(sample.get(), out);
}

// Номер кадра восстанавливается по времени: аппаратный MFT может молча пропустить кадр.
Error H264Encoder::collect(IMFSample* sample, std::vector<VideoPacket>& out) {
    VideoPacket packet;
    HRESULT hr = sampleBytes(sample, packet.data);
    LONGLONG time = 0;
    if (SUCCEEDED(hr)) hr = sample->GetSampleTime(&time);
    if (FAILED(hr)) return mfError(ErrorCode::EncoderFailed, hr);
    if (packet.data.empty()) return {};

    const Ticks half = kTicksPerSecond / profile_.fps / 2;
    bool found = false;
    while (!submitted_.empty() && submitted_.front().time <= time + half) {
        packet.frame = submitted_.front().number;
        found = std::llabs(submitted_.front().time - time) <= half;
        submitted_.pop_front();
    }
    if (!found) return mfError(ErrorCode::EncoderFailed, MF_E_NO_SAMPLE_TIMESTAMP);

    H264Info info = inspectH264(packet.data.data(), packet.data.size());
    packet.key = info.keyFrame;
    if (format_.parameterSets.empty()) readParameterSets();
    if (format_.parameterSets.empty()) format_.parameterSets = std::move(info.parameterSets);
    out.push_back(std::move(packet));
    return {};
}

void H264Encoder::readParameterSets() {
    winrt::com_ptr<IMFMediaType> type;
    if (FAILED(mft_->GetOutputCurrentType(outputId_, type.put()))) return;
    auto blob = blobAttribute(type.get(), MF_MT_MPEG_SEQUENCE_HEADER);
    if (!blob.empty()) format_.parameterSets = std::move(blob);
}

Error H264Encoder::pumpEvents(std::vector<VideoPacket>& out) {
    for (int i = 0; i < kMaxOutputsPerCall; ++i) {
        winrt::com_ptr<IMFMediaEvent> event;
        HRESULT hr = events_->GetEvent(MF_EVENT_FLAG_NO_WAIT, event.put());
        if (hr == MF_E_NO_EVENTS_AVAILABLE) return {};
        MediaEventType type = MEUnknown;
        HRESULT status = S_OK;
        if (SUCCEEDED(hr)) hr = event->GetType(&type);
        if (SUCCEEDED(hr)) hr = event->GetStatus(&status);
        if (SUCCEEDED(hr)) hr = status;
        if (FAILED(hr)) return mfError(ErrorCode::EncoderFailed, hr);
        if (type == METransformNeedInput) {
            ++needInput_;
        } else if (type == METransformDrainComplete) {
            drained_ = true;
        } else if (type == METransformHaveOutput) {
            bool more = false;  // на одно событие ровно один ProcessOutput
            if (Error error = takeOutput(out, more)) return error;
        } else if (type == MEError) {
            return mfError(ErrorCode::EncoderFailed, E_FAIL);
        }
    }
    return {};
}

Error H264Encoder::submitAsync(IMFSample* sample, std::vector<VideoPacket>& out) {
    const ULONGLONG deadline = ::GetTickCount64() + kEventTimeoutMs;
    const auto since = std::chrono::steady_clock::now();
    for (;;) {
        if (Error error = pumpEvents(out)) return error;
        if (needInput_ > 0) {
            const HRESULT hr = mft_->ProcessInput(inputId_, sample, 0);
            if (SUCCEEDED(hr)) break;
            // NOTACCEPTING после NeedInput встречается у драйверов: повторяем тот же сэмпл.
            if (hr != MF_E_NOTACCEPTING) return mfError(ErrorCode::EncoderFailed, hr);
        }
        if (::GetTickCount64() >= deadline) return timedOut();
        waitForEvent(since);
    }
    --needInput_;
    return pumpEvents(out);
}

Error H264Encoder::drainAsync(std::vector<VideoPacket>& out) {
    drained_ = false;
    HRESULT hr = mft_->ProcessMessage(MFT_MESSAGE_COMMAND_DRAIN, 0);
    if (FAILED(hr)) return mfError(ErrorCode::EncoderFailed, hr);
    ULONGLONG deadline = ::GetTickCount64() + kEventTimeoutMs;
    auto since = std::chrono::steady_clock::now();
    while (!drained_) {
        const std::size_t before = out.size();
        if (Error error = pumpEvents(out)) return error;
        const ULONGLONG time = ::GetTickCount64();
        if (out.size() != before) {
            deadline = time + kEventTimeoutMs;
            since = std::chrono::steady_clock::now();
        }
        if (time >= deadline) return timedOut();
        if (!drained_) waitForEvent(since);
    }
    needInput_ = 0;
    hr = mft_->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0);
    return check(ErrorCode::EncoderFailed, hr);
}

Result<std::unique_ptr<VideoEncoder>> VideoEncoder::create(const EncodeProfile& profile, EncoderKind kind) {
    return guarded(ErrorCode::EncoderUnavailable, [&]() -> Result<std::unique_ptr<VideoEncoder>> {
        auto encoder = std::make_unique<H264Encoder>(profile, kind);
        if (Error error = encoder->open()) return error;
        return std::unique_ptr<VideoEncoder>(std::move(encoder));
    });
}

}  // namespace sk
