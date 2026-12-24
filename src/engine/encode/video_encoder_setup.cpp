#include "video_encoder_mft.h"

#include <codecapi.h>
#include <wmcodecdsp.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <iterator>
#include <mutex>
#include <string>

#include "../platform/journal.h"

namespace sk {
namespace {

VARIANT uintVariant(ULONG value) {
    VARIANT v{};
    v.vt = VT_UI4;
    v.ulVal = value;
    return v;
}

void commonVideoAttributes(HrChain& chain, IMFMediaType* type, SizeI frame, int fps) {
    chain(type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video));
    chain(::MFSetAttributeSize(type, MF_MT_FRAME_SIZE, static_cast<UINT32>(frame.w), static_cast<UINT32>(frame.h)));
    chain(::MFSetAttributeRatio(type, MF_MT_FRAME_RATE, static_cast<UINT32>(fps), 1));
    chain(::MFSetAttributeRatio(type, MF_MT_PIXEL_ASPECT_RATIO, 1, 1));
    chain(type->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive));
    chain(type->SetUINT32(MF_MT_VIDEO_PRIMARIES, MFVideoPrimaries_BT709));
    chain(type->SetUINT32(MF_MT_TRANSFER_FUNCTION, MFVideoTransFunc_709));
    chain(type->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709));
    chain(type->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235));
}

// Для журнала годится только латиница: знак ® и подобные отбрасываются.
std::string textAttribute(IMFAttributes* attributes, REFGUID key) {
    wchar_t text[96]{};
    if (FAILED(attributes->GetString(key, text, static_cast<UINT32>(std::size(text)), nullptr))) return {};
    std::string out;
    for (const wchar_t* c = text; *c; ++c)
        if (*c >= L' ' && *c < 0x7F) out.push_back(static_cast<char>(*c));
    return out;
}

std::string guidText(REFGUID id) {
    wchar_t text[40]{};
    if (::StringFromGUID2(id, text, static_cast<int>(std::size(text))) != 39) return {};
    std::string out;
    for (int i = 1; i < 37; ++i) out.push_back(static_cast<char>(text[i]));  // без фигурных скобок
    return out;
}

std::string classId(IMFActivate* activate) {
    GUID id{};
    return SUCCEEDED(activate->GetGUID(MFT_TRANSFORM_CLSID_Attribute, &id)) ? guidText(id) : std::string{};
}

std::atomic<std::uint64_t> activations{0};

// Память общая на процесс: проверка и запись открывают кодировщик в разных потоках.
struct SharedMemory {
    std::mutex mutex;
    CandidateMemory candidates;
    std::vector<CandidateId> found;  // последний список Windows
};
SharedMemory& sharedMemory() {
    static SharedMemory memory;
    return memory;
}

std::vector<CandidateId> identify(const std::vector<winrt::com_ptr<IMFActivate>>& found) {
    std::vector<CandidateId> ids;
    for (const auto& activate : found) {
        CandidateId id;
        id.id = classId(activate.get());
        wchar_t* address = nullptr;
        UINT32 length = 0;
        if (SUCCEEDED(activate->GetAllocatedString(MFT_ENUM_HARDWARE_URL_Attribute, &address, &length))) {
            id.address.assign(address, length);
            ::CoTaskMemFree(address);
        }
        ids.push_back(std::move(id));
    }
    numberCopies(ids);
    return ids;
}

// Кодировщик требует текстур Direct3D или работает не так, как обязан аппаратный. Другой размер кадра не поможет.
bool refusesAlways(const Error& error) {
    return error.native == static_cast<std::int32_t>(MF_E_UNSUPPORTED_D3D_TYPE) ||
           error.native == static_cast<std::int32_t>(E_NOTIMPL) || error.native == static_cast<std::int32_t>(E_NOINTERFACE);
}

void journalRefusal(std::size_t index, const char* step, const EncoderIdentity& who, const Error& error) {
    char native[16]{};
    std::snprintf(native, sizeof(native), "0x%08X", static_cast<unsigned>(error.native));
    journal("encoder.refused", "n=" + std::to_string(index) + " step=" + step + " name=" + who.name.substr(0, 36) +
                                   " vendor=" + who.vendor + " error=" + native + " id=" + who.id);
}

EncodeLoad loadOf(const EncodeProfile& profile) { return {profile.frame, profile.fps, profile.videoBitrate}; }

}  // namespace

std::uint64_t hardwareActivations() { return activations.load(); }

bool hardwareLeft(const EncodeProfile& profile) {
    SharedMemory& memory = sharedMemory();
    const std::lock_guard lock(memory.mutex);
    return !memory.candidates.order(memory.found, loadOf(profile)).empty();
}

void H264Encoder::judge(const Error& why) {
    if (kind_ != EncoderKind::Hardware) return;
    if (why) journalRefusal(candidateIndex_, "check", identity_, why);
    SharedMemory& memory = sharedMemory();
    const std::lock_guard lock(memory.mutex);
    if (why) memory.candidates.rejected(candidate_, loadOf(profile_), why);
    else memory.candidates.accepted(candidate_, loadOf(profile_));
}

H264Encoder::H264Encoder(const EncodeProfile& profile, EncoderKind which) : profile_(profile), kind_(which) {
    format_.frame = profile.frame;
    format_.fps = profile.fps;
    format_.bitrate = profile.videoBitrate;
}

H264Encoder::~H264Encoder() { release(); }

void H264Encoder::release() {
    events_ = nullptr;
    codec_ = nullptr;
    if (mft_) {
        mft_->ProcessMessage(MFT_MESSAGE_COMMAND_FLUSH, 0);
        mft_->ProcessMessage(MFT_MESSAGE_NOTIFY_END_STREAMING, 0);
        // Асинхронный MFT держит рабочие потоки, пока его явно не остановить.
        if (auto shutdown = mft_.try_as<IMFShutdown>()) shutdown->Shutdown();
        mft_ = nullptr;
    }
    if (activate_) {
        activate_->ShutdownObject();
        activate_ = nullptr;
    }
}

Error H264Encoder::open() {
    if (env_.error()) return env_.error();
    if (profile_.frame.w < 16 || profile_.frame.h < 16 || profile_.frame.w % 2 || profile_.frame.h % 2 ||
        profile_.fps <= 0 || profile_.videoBitrate <= 0) {
        return Error{ErrorCode::InvalidArgument};
    }
    return kind_ == EncoderKind::Software ? openSoftware() : openHardware();
}

Error H264Encoder::openSoftware() {
    const HRESULT hr = ::CoCreateInstance(CLSID_CMSH264EncoderMFT, nullptr, CLSCTX_INPROC_SERVER,
                                          __uuidof(IMFTransform), mft_.put_void());
    if (FAILED(hr)) return mfError(ErrorCode::EncoderUnavailable, hr);
    identity_.name = "Microsoft H264 Encoder MFT";
    identity_.id = guidText(CLSID_CMSH264EncoderMFT);
    return configure();
}

void H264Encoder::readIdentity() {
    identity_.name = textAttribute(activate_.get(), MFT_FRIENDLY_NAME_Attribute);
    identity_.vendor = textAttribute(activate_.get(), MFT_ENUM_HARDWARE_VENDOR_ID_Attribute);
    identity_.id = classId(activate_.get());
}

Error H264Encoder::openHardware() {
    const MFT_REGISTER_TYPE_INFO input{MFMediaType_Video, MFVideoFormat_NV12};
    const MFT_REGISTER_TYPE_INFO output{MFMediaType_Video, MFVideoFormat_H264};
    IMFActivate** list = nullptr;
    UINT32 count = 0;
    const HRESULT hr = ::MFTEnumEx(MFT_CATEGORY_VIDEO_ENCODER, MFT_ENUM_FLAG_HARDWARE | MFT_ENUM_FLAG_SORTANDFILTER,
                                   &input, &output, &list, &count);
    if (FAILED(hr)) return mfError(ErrorCode::EncoderUnavailable, hr);
    std::vector<winrt::com_ptr<IMFActivate>> found(count);
    for (UINT32 i = 0; i < count; ++i) found[i].attach(list[i]);
    ::CoTaskMemFree(list);

    const std::vector<CandidateId> ids = identify(found);
    const EncodeLoad load = loadOf(profile_);
    SharedMemory& memory = sharedMemory();
    std::vector<std::size_t> tries;
    Error last;
    {
        const std::lock_guard lock(memory.mutex);
        memory.found = ids;
        tries = memory.candidates.order(ids, load);
        last = memory.candidates.lastRefusal(ids);
    }
    if (!last) last = Error{ErrorCode::EncoderUnavailable, static_cast<std::int32_t>(MF_E_TOPO_CODEC_NOT_FOUND)};
    for (const std::size_t i : tries) {
        activate_ = found[i];
        readIdentity();
        ++activations;
        const HRESULT activated = activate_->ActivateObject(__uuidof(IMFTransform), mft_.put_void());
        last = FAILED(activated) ? mfError(ErrorCode::EncoderUnavailable, activated) : configure();
        {
            const std::lock_guard lock(memory.mutex);
            if (last) memory.candidates.refused(ids[i], load, last, refusesAlways(last));
            else memory.candidates.opened(ids[i], load);
        }
        if (!last) {
            candidate_ = ids[i];
            candidateIndex_ = i;
            return {};
        }
        journalRefusal(i, FAILED(activated) ? "activate" : "configure", identity_, last);
        ++identity_.skipped;
        identity_.skippedError = last;
        release();
    }
    return last;
}

Error H264Encoder::configure() {
    if (kind_ == EncoderKind::Hardware) {
        winrt::com_ptr<IMFAttributes> attributes;
        HRESULT hr = mft_->GetAttributes(attributes.put());
        if (SUCCEEDED(hr) && !::MFGetAttributeUINT32(attributes.get(), MF_TRANSFORM_ASYNC, FALSE)) {
            hr = E_NOTIMPL;  // аппаратный MFT обязан быть асинхронным
        }
        if (SUCCEEDED(hr)) hr = attributes->SetUINT32(MF_TRANSFORM_ASYNC_UNLOCK, TRUE);
        if (FAILED(hr)) return mfError(ErrorCode::EncoderUnavailable, hr);
        events_ = mft_.try_as<IMFMediaEventGenerator>();
        if (!events_) return mfError(ErrorCode::EncoderUnavailable, E_NOINTERFACE);
    }

    DWORD input = 0, output = 0;
    if (SUCCEEDED(mft_->GetStreamIDs(1, &input, 1, &output))) {
        inputId_ = input;
        outputId_ = output;
    } else {
        inputId_ = outputId_ = 0;
    }

    // IID из strmiids, а не __uuidof: так собирается и MinGW, где у ICodecAPI нет привязанного UUID.
    if (FAILED(mft_->QueryInterface(IID_ICodecAPI, codec_.put_void()))) codec_ = nullptr;
    configureCodec();

    HRESULT hr = setOutputType(eAVEncH264VProfile_High);
    if (FAILED(hr)) hr = setOutputType(eAVEncH264VProfile_Main);
    if (SUCCEEDED(hr)) hr = setInputType();
    if (SUCCEEDED(hr)) hr = mft_->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);
    if (SUCCEEDED(hr)) hr = mft_->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0);
    if (FAILED(hr)) return mfError(ErrorCode::EncoderUnavailable, hr);
    needInput_ = 0;
    readParameterSets();
    return {};
}

// Свойства необязательные: что кодировщик не принял, то остаётся по умолчанию, пригодность
// результата проверяет checkEncoder. Задаются до типов — так требует кодировщик Microsoft.
void H264Encoder::configureCodec() {
    if (!codec_) return;
    auto set = [this](const GUID& key, VARIANT value) { return SUCCEEDED(codec_->SetValue(&key, &value)); };

    const GUID rateControl = CODECAPI_AVEncCommonRateControlMode;
    for (const ULONG mode : {static_cast<ULONG>(eAVEncCommonRateControlMode_PeakConstrainedVBR),
                             static_cast<ULONG>(eAVEncCommonRateControlMode_CBR),
                             static_cast<ULONG>(eAVEncCommonRateControlMode_UnconstrainedVBR)}) {
        if (set(rateControl, uintVariant(mode))) break;
    }
    const auto mean = static_cast<ULONG>(profile_.videoBitrate);
    set(CODECAPI_AVEncCommonMeanBitRate, uintVariant(mean));
    set(CODECAPI_AVEncCommonMaxBitRate, uintVariant(mean + mean / 2));
    set(CODECAPI_AVEncMPVDefaultBPictureCount, uintVariant(0));

    // Опорные кадры заказывает SegmentWriter. Без такой возможности держим короткий GOP, иначе
    // фрагменты перестали бы закрываться.
    const GUID forceKey = CODECAPI_AVEncVideoForceKeyFrame;
    const bool canForce = codec_->IsSupported(&forceKey) == S_OK;
    set(CODECAPI_AVEncMPVGOPSize, uintVariant(static_cast<ULONG>(profile_.fps * (canForce ? 600 : 5))));

    VARIANT lowLatency{};
    lowLatency.vt = VT_BOOL;
    lowLatency.boolVal = VARIANT_TRUE;
    set(CODECAPI_AVLowLatencyMode, lowLatency);
}

HRESULT H264Encoder::setOutputType(UINT32 profileValue) {
    winrt::com_ptr<IMFMediaType> type;
    HrChain chain;
    chain(::MFCreateMediaType(type.put()));
    if (FAILED(chain.hr)) return chain.hr;
    commonVideoAttributes(chain, type.get(), profile_.frame, profile_.fps);
    chain(type->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264));
    chain(type->SetUINT32(MF_MT_AVG_BITRATE, static_cast<UINT32>(profile_.videoBitrate)));
    chain(type->SetUINT32(MF_MT_MPEG2_PROFILE, profileValue));
    if (FAILED(chain.hr)) return chain.hr;
    return mft_->SetOutputType(outputId_, type.get(), 0);
}

HRESULT H264Encoder::setInputType() {
    winrt::com_ptr<IMFMediaType> type;
    HrChain chain;
    chain(::MFCreateMediaType(type.put()));
    if (FAILED(chain.hr)) return chain.hr;
    commonVideoAttributes(chain, type.get(), profile_.frame, profile_.fps);
    chain(type->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12));
    chain(type->SetUINT32(MF_MT_DEFAULT_STRIDE, static_cast<UINT32>(profile_.frame.w)));
    chain(type->SetUINT32(MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE));
    if (FAILED(chain.hr)) return chain.hr;
    const HRESULT hr = mft_->SetInputType(inputId_, type.get(), 0);
    if (FAILED(hr)) return hr;

    // Кодировщик вправе потребовать выровненную строку.
    stride_ = profile_.frame.w;
    winrt::com_ptr<IMFMediaType> current;
    if (SUCCEEDED(mft_->GetInputCurrentType(inputId_, current.put()))) {
        const auto reported = static_cast<INT32>(::MFGetAttributeUINT32(current.get(), MF_MT_DEFAULT_STRIDE, 0));
        stride_ = (std::max)(stride_, static_cast<int>(reported));
    }
    return S_OK;
}

}  // namespace sk
