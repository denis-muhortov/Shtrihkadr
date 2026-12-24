// Операции с видеокартой по одной. Если запись копит дескрипторы, эти ряды называют операцию: на машине без
// видеокарты они ровные, поэтому смысл имеют только на компьютере с настоящим драйвером.
#include <d3d11.h>
#include <dxgi.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mftransform.h>
#include <winrt/base.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "../../src/engine/encode/encoders.h"
#include "../../src/engine/encode/video_encoder_mft.h"
#include "../../src/engine/record/support.h"
#include "../check.h"
#include "handle_count.h"

using namespace sk;
using handletest::steady;

namespace {

constexpr int kCycles = 20;

std::string latin(const wchar_t* text) {
    std::string out;
    for (; *text; ++text)
        if (*text >= L' ' && *text < 0x7F) out.push_back(static_cast<char>(*text));
    return out;
}

struct Adapter {
    winrt::com_ptr<IDXGIAdapter1> adapter;
    std::string name;
};

std::vector<Adapter> hardwareAdapters() {
    std::vector<Adapter> found;
    winrt::com_ptr<IDXGIFactory1> factory;
    if (FAILED(::CreateDXGIFactory1(__uuidof(IDXGIFactory1), factory.put_void()))) return found;
    for (UINT i = 0;; ++i) {
        winrt::com_ptr<IDXGIAdapter1> adapter;
        if (FAILED(factory->EnumAdapters1(i, adapter.put()))) return found;
        DXGI_ADAPTER_DESC1 desc{};
        if (FAILED(adapter->GetDesc1(&desc)) || (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) continue;
        found.push_back({adapter, latin(desc.Description)});
    }
}

std::vector<winrt::com_ptr<IMFActivate>> hardwareEncoders() {
    const MFT_REGISTER_TYPE_INFO input{MFMediaType_Video, MFVideoFormat_NV12};
    const MFT_REGISTER_TYPE_INFO output{MFMediaType_Video, MFVideoFormat_H264};
    IMFActivate** list = nullptr;
    UINT32 count = 0;
    std::vector<winrt::com_ptr<IMFActivate>> found;
    if (FAILED(::MFTEnumEx(MFT_CATEGORY_VIDEO_ENCODER, MFT_ENUM_FLAG_HARDWARE | MFT_ENUM_FLAG_SORTANDFILTER, &input,
                           &output, &list, &count))) {
        return found;
    }
    found.resize(count);
    for (UINT32 i = 0; i < count; ++i) found[i].attach(list[i]);
    ::CoTaskMemFree(list);
    return found;
}

std::string encoderName(IMFActivate* activate) {
    wchar_t text[96]{};
    return SUCCEEDED(activate->GetString(MFT_FRIENDLY_NAME_Attribute, text, 96, nullptr)) ? latin(text) : "без имени";
}

bool activateOnce(std::size_t index) {
    const auto list = hardwareEncoders();
    if (index >= list.size()) return false;
    winrt::com_ptr<IMFTransform> transform;
    const HRESULT hr = list[index]->ActivateObject(__uuidof(IMFTransform), transform.put_void());
    if (transform) {
        if (const auto shutdown = transform.try_as<IMFShutdown>()) shutdown->Shutdown();
        transform = nullptr;
    }
    list[index]->ShutdownObject();
    return SUCCEEDED(hr);
}

}  // namespace

TEST(handles_gpu_device_is_released) {
    const auto adapters = hardwareAdapters();
    if (adapters.empty()) std::printf("  ПРОПУСК: видеокарты нет\n");
    for (const auto& [adapter, name] : adapters) {
        CHECK(steady(("устройство D3D11, " + name).c_str(), [&, card = adapter.get()] {
            winrt::com_ptr<ID3D11Device> device;
            winrt::com_ptr<ID3D11DeviceContext> context;
            return SUCCEEDED(::D3D11CreateDevice(card, D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                                 nullptr, 0, D3D11_SDK_VERSION, device.put(), nullptr, context.put()));
        }, kCycles));
    }
}

// Как в программе: сначала проба, она и делает кандидата проверенным. Первые кандидаты могут её не пройти.
static bool hardwareProven() {
    for (int i = 0; i < 3 * CandidateMemory::kFirstTries; ++i)
        if (checkEncoder(record::encodeProfile({1204, 680}, VideoSettings{}), EncoderKind::Hardware)) return true;
    return false;
}

// Кандидата, который программе не подошёл, она повторно не открывает, поэтому его ряд — сведения о драйвере, а не
// требование: на физическом ПК первый AMD теряет при активации Event, Key и WaitCompletionPacket. Кодировщик,
// которым программа пишет, обязан быть ровным.
TEST(handles_gpu_encoder_activation_is_released) {
    CHECK(steady("список аппаратных кодировщиков", [] { (void)hardwareEncoders(); return true; }, kCycles));
    const auto list = hardwareEncoders();
    if (list.empty()) std::printf("  ПРОПУСК: аппаратного кодировщика нет\n");
    std::string used;
    if (hardwareProven()) {
        if (const auto encoder = VideoEncoder::create(record::encodeProfile({1204, 680}, VideoSettings{}), EncoderKind::Hardware))
            used = encoder.value()->identity().name;
    }
    std::printf("  программа пишет: %s\n", used.empty() ? "программным кодировщиком" : used.c_str());
    for (std::size_t i = 0; i < list.size(); ++i) {
        const std::string name = encoderName(list[i].get());
        const bool ok = steady(("активация без настройки, " + name).c_str(), [i] { return activateOnce(i); }, kCycles);
        // У одноимённых не видно, который из них пишет: их ряды только печатаются.
        const auto same = std::count_if(list.begin(), list.end(), [&](const auto& other) { return encoderName(other.get()) == name; });
        if (name == used && same == 1) CHECK(ok);
        else if (!ok) std::printf("    теряет драйвер; если программа им не пишет, повторно она его не открывает\n");
    }
}

// Причина D1: перед каждой записью активировались все кандидаты по порядку. Теперь неподошедшие пробуются один раз,
// и каждое следующее открытие — ровно одна активация, в том числе с другим размером кадра.
TEST(handles_gpu_encoder_search_happens_once) {
    if (!VideoEncoder::create(record::encodeProfile({1204, 680}, VideoSettings{}), EncoderKind::Hardware)) {
        std::printf("  ПРОПУСК: аппаратного кодировщика нет\n");
        // Но и тогда попытки кончаются: дальше отказавшее не открывается.
        const auto refuse = [] {
            CHECK(!VideoEncoder::create(record::encodeProfile({1204, 680}, VideoSettings{}), EncoderKind::Hardware).ok());
        };
        for (int i = 0; i < CandidateMemory::kFirstRefusals; ++i) refuse();
        const auto before = hardwareActivations();
        refuse();
        CHECK_EQ(hardwareActivations(), before);
        return;
    }
    if (!hardwareProven()) {
        std::printf("  ПРОПУСК: пробу не прошёл ни один аппаратный кодировщик\n");
        return;
    }
    int opened = 0;
    const auto before = hardwareActivations();
    for (const SizeI frame : {SizeI{1204, 680}, SizeI{1280, 720}, SizeI{1920, 1080}, SizeI{1204, 680}}) {
        const auto encoder = VideoEncoder::create(record::encodeProfile(frame, VideoSettings{}), EncoderKind::Hardware);
        REQUIRE(encoder.ok());
        CHECK_EQ(encoder.value()->identity().skipped, 0);
        ++opened;
    }
    std::printf("  открыто %d, активаций %d\n", opened, static_cast<int>(hardwareActivations() - before));
    CHECK_EQ(static_cast<int>(hardwareActivations() - before), opened);
}

// Один открытый кодировщик на много потоков: растёт ли число дескрипторов, если его не создавать заново,
// и начинается ли каждый новый поток с опорного кадра.
TEST(handles_gpu_encoder_reuse_is_steady) {
    const EncodeProfile profile = record::encodeProfile({1204, 680}, VideoSettings{});
    auto encoder = VideoEncoder::create(profile, EncoderKind::Hardware);
    if (!encoder) {
        std::printf("  ПРОПУСК: аппаратного кодировщика нет\n");
        return;
    }
    std::printf("  %s\n", encoder.value()->identity().name.c_str());
    const Image frame({1204, 680});
    std::int64_t number = 0;
    CHECK(steady("один кодировщик, новый поток каждый раз", [&] {
        std::vector<VideoPacket> packets;
        for (int i = 0; i < 5; ++i)
            if (encoder.value()->encode(frame, number++, i == 0, packets)) return false;
        return !encoder.value()->drain(packets) && packets.size() == 5 && packets.front().key;
    }, kCycles));
}
