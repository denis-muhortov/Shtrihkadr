#include "../../core/video/pixel_convert.h"
#include "encoders.h"
#include "mf_util.h"
#include "nv12_image.h"
#include "video_encoder_mft.h"

#include <wmcodecdsp.h>

#include <chrono>
#include <cstdlib>

namespace sk {
namespace {

constexpr int kFrames = 12;
constexpr int kForcedKey = 6;
constexpr int kColorTolerance = 40;

struct Bgr {
    std::uint8_t b, g, r;
};
constexpr Bgr kQuadrants[4] = {{40, 40, 200}, {40, 180, 40}, {200, 60, 40}, {128, 128, 128}};

// Четыре цветных четверти и светлая полоса, сдвигающаяся по кадрам.
Image testFrame(SizeI size, int number) {
    Image image(size);
    for (int y = 0; y < size.h; ++y) {
        std::uint8_t* row = image.row(y);
        for (int x = 0; x < size.w; ++x) {
            const Bgr c = kQuadrants[(y >= size.h / 2 ? 2 : 0) + (x >= size.w / 2 ? 1 : 0)];
            const bool stripe = y < size.h / 16 && (x + number * 8) % 64 < 16;
            row[x * 4 + 0] = static_cast<std::uint8_t>(stripe ? 235 : c.b);
            row[x * 4 + 1] = static_cast<std::uint8_t>(stripe ? 235 : c.g);
            row[x * 4 + 2] = static_cast<std::uint8_t>(stripe ? 235 : c.r);
            row[x * 4 + 3] = 255;
        }
    }
    return image;
}

bool colorsMatch(const Image& image, SizeI size) {
    if (image.size != size) return false;
    for (int i = 0; i < 4; ++i) {
        const int x = size.w / 4 + (i % 2) * (size.w / 2);
        const int y = size.h / 4 + (i / 2) * (size.h / 2);
        const std::uint8_t* p = image.row(y) + x * 4;
        const Bgr c = kQuadrants[i];
        if (std::abs(p[0] - c.b) > kColorTolerance || std::abs(p[1] - c.g) > kColorTolerance ||
            std::abs(p[2] - c.r) > kColorTolerance) {
            return false;
        }
    }
    return true;
}

// Декодер Microsoft без файла: первый кадр из потока кодировщика.
class FirstFrameDecoder {
public:
    HRESULT open(const VideoFormat& format) {
        HRESULT hr = ::CoCreateInstance(CLSID_CMSH264DecoderMFT, nullptr, CLSCTX_INPROC_SERVER,
                                        __uuidof(IMFTransform), mft_.put_void());
        if (FAILED(hr)) return hr;
        winrt::com_ptr<IMFMediaType> type;
        HrChain chain;
        chain(::MFCreateMediaType(type.put()));
        if (FAILED(chain.hr)) return chain.hr;
        chain(type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video));
        chain(type->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264));
        chain(::MFSetAttributeSize(type.get(), MF_MT_FRAME_SIZE, static_cast<UINT32>(format.frame.w),
                                   static_cast<UINT32>(format.frame.h)));
        chain(type->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive));
        chain(mft_->SetInputType(0, type.get(), 0));
        if (FAILED(chain.hr)) return chain.hr;
        chain(renegotiateOutput(mft_.get(), 0, MFVideoFormat_NV12));
        chain(mft_->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0));
        chain(mft_->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0));
        return chain.hr;
    }

    HRESULT decode(const std::vector<VideoPacket>& packets, const VideoFormat& format, Image& out) {
        const int fps = format.fps;
        for (const VideoPacket& packet : packets) {
            // Часть кодировщиков не кладёт SPS/PPS в поток, а декодеру без файла взять их больше негде.
            std::vector<std::uint8_t> data = packet.data;
            if (&packet == &packets.front() && inspectH264(data.data(), data.size()).parameterSets.empty()) {
                data.insert(data.begin(), format.parameterSets.begin(), format.parameterSets.end());
            }
            winrt::com_ptr<IMFSample> sample;
            HRESULT hr = makeSample(data.data(), data.size(), frameToTicks(packet.frame, fps),
                                    kTicksPerSecond / fps, sample);
            if (SUCCEEDED(hr)) hr = mft_->ProcessInput(0, sample.get(), 0);
            if (hr == MF_E_NOTACCEPTING) {
                hr = pull(out);
                if (FAILED(hr) || !out.empty()) return hr;
                hr = mft_->ProcessInput(0, sample.get(), 0);
            }
            if (SUCCEEDED(hr)) hr = pull(out);
            if (FAILED(hr) || !out.empty()) return hr;
        }
        HRESULT hr = mft_->ProcessMessage(MFT_MESSAGE_COMMAND_DRAIN, 0);
        if (SUCCEEDED(hr)) hr = pull(out);
        if (SUCCEEDED(hr) && out.empty()) hr = MF_E_TRANSFORM_NEED_MORE_INPUT;
        return hr;
    }

private:
    // S_OK и при нехватке входа; out заполняется первым же кадром.
    HRESULT pull(Image& out) {
        for (int i = 0; i < 64 && out.empty(); ++i) {
            winrt::com_ptr<IMFSample> sample;
            HRESULT hr = processOutput(mft_.get(), 0, 0, sample);
            if (hr == MF_E_TRANSFORM_NEED_MORE_INPUT) return S_OK;
            if (hr == MF_E_TRANSFORM_STREAM_CHANGE) {
                hr = renegotiateOutput(mft_.get(), 0, MFVideoFormat_NV12);
                if (FAILED(hr)) return hr;
                continue;
            }
            if (FAILED(hr) || !sample) return hr;
            winrt::com_ptr<IMFMediaType> type;
            hr = mft_->GetOutputCurrentType(0, type.put());
            if (SUCCEEDED(hr)) hr = nv12SampleToImage(sample.get(), type.get(), out);
            return hr;
        }
        return S_OK;
    }

    winrt::com_ptr<IMFTransform> mft_;
};

// step — что проверяется сейчас: по одному коду ошибки не видно, чем кодировщик не подошёл.
Result<EncoderCheck> probe(VideoEncoder& encoder, const EncodeProfile& profile, EncoderKind kind, const char*& step) {
    step = "encode";

    const Image frames[2] = {testFrame(profile.frame, 0), testFrame(profile.frame, 1)};
    std::vector<VideoPacket> packets;
    // Первый кадр включает разогрев кодировщика и в замер не входит.
    std::chrono::steady_clock::time_point begin;
    for (int i = 0; i < kFrames; ++i) {
        if (Error error = encoder.encode(frames[i % 2], i, i == kForcedKey, packets)) return error;
        if (i == 0) begin = std::chrono::steady_clock::now();
    }
    if (Error error = encoder.drain(packets)) return error;
    const std::chrono::duration<double, std::milli> spent = std::chrono::steady_clock::now() - begin;

    bool forced = false;
    for (const VideoPacket& p : packets) forced = forced || (p.key && p.frame == kForcedKey);
    // Аппаратный путь без кадра по требованию не годится: фрагменты не закрывались бы вовремя.
    step = "packets";
    if (packets.empty() || !packets.front().key || packets.front().frame != 0) return Error{ErrorCode::EncoderFailed};
    step = "forcedkey";
    if (kind == EncoderKind::Hardware && !forced) return Error{ErrorCode::EncoderFailed};

    step = "decode";
    FirstFrameDecoder decoder;
    Image decoded;
    HRESULT hr = decoder.open(encoder.format());
    if (SUCCEEDED(hr)) hr = decoder.decode(packets, encoder.format(), decoded);
    if (FAILED(hr)) return mfError(ErrorCode::EncoderFailed, hr);
    step = "colors";
    if (!colorsMatch(decoded, profile.frame)) return Error{ErrorCode::EncoderFailed};

    EncoderCheck result;
    result.kind = kind;
    result.msPerFrame = spent.count() / (kFrames - 1);
    result.realtime = result.msPerFrame <= 700.0 / profile.fps;
    return result;
}

Result<EncoderCheck> tryKind(const EncodeProfile& profile, EncoderKind kind, const char*& step) {
    auto created = VideoEncoder::create(profile, kind);
    if (!created) return created.error();
    auto result = probe(*created.value(), profile, kind, step);
    created.value()->judge(result ? Error{} : result.error());
    return result;
}

}  // namespace

Result<EncoderCheck> checkEncoder(const EncodeProfile& profile, std::optional<EncoderKind> only) {
    return guarded(ErrorCode::EncoderFailed, [&]() -> Result<EncoderCheck> {
        MfEnv env;
        if (env.error()) return env.error();
        Error last{ErrorCode::EncoderUnavailable};
        Error hardware;
        const char* hardwareStep = "";
        for (const EncoderKind kind : {EncoderKind::Hardware, EncoderKind::Software}) {
            if (only && *only != kind) continue;
            const char* step = "";
            auto result = tryKind(profile, kind, step);
            if (result) {
                result.value().hardware = hardware;
                result.value().hardwareStep = hardwareStep;
                result.value().settled = only || kind == EncoderKind::Hardware || !hardwareLeft(profile);
                return result;
            }
            last = result.error();
            if (kind == EncoderKind::Hardware) {
                hardware = last;
                hardwareStep = step;
            }
        }
        return last;
    });
}

}  // namespace sk
