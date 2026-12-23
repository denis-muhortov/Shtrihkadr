#include "../../src/engine/platform/win.h"  // первым: NOMINMAX до системных заголовков

#include <audioclient.h>
#include <mmdeviceapi.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <set>
#include <thread>
#include <vector>

#include "../../src/core/base/time.h"
#include "../../src/engine/audio/audio_capture.h"
#include "../../src/engine/audio/audio_devices.h"
#include "../../src/engine/audio/pcm_convert.h"
#include "../../src/engine/audio/wasapi_stream.h"
#include "../../src/engine/platform/clock.h"
#include "../check.h"

using namespace sk;

namespace {

constexpr float kAmplitude = 0.3f;

WAVEFORMATEX pcmFormat(WORD tag, WORD channels, DWORD rate, WORD bits) {
    WAVEFORMATEX format{};
    format.wFormatTag = tag;
    format.nChannels = channels;
    format.nSamplesPerSec = rate;
    format.wBitsPerSample = bits;
    format.nBlockAlign = static_cast<WORD>(channels * (bits / 8));
    format.nAvgBytesPerSec = rate * format.nBlockAlign;
    return format;
}

// Синус 440 Гц в устройство вывода по умолчанию, пока объект жив.
class TonePlayer {
public:
    TonePlayer() : thread_([this] { run(); }) { ::WaitForSingleObject(ready_.get(), 5'000); }
    ~TonePlayer() {
        ::SetEvent(stop_.get());
        thread_.join();
    }
    TonePlayer(const TonePlayer&) = delete;
    TonePlayer& operator=(const TonePlayer&) = delete;

    bool playing() const { return playing_; }

private:
    void run() {
        const ComScope com;
        play();
        ::SetEvent(ready_.get());
    }

    void play() {
        winrt::com_ptr<IMMDeviceEnumerator> enumerator;
        winrt::com_ptr<IMMDevice> device;
        winrt::com_ptr<IAudioClient> client;
        winrt::com_ptr<IAudioRenderClient> render;
        if (FAILED(::CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                      IID_PPV_ARGS(enumerator.put())))) {
            return;
        }
        if (FAILED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, device.put()))) return;
        if (FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, client.put_void()))) return;
        const WAVEFORMATEX format = pcmFormat(WAVE_FORMAT_IEEE_FLOAT, 2, 48'000, 32);
        const DWORD flags = AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
        if (FAILED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 2'000'000, 0, &format, nullptr))) return;
        UINT32 capacity = 0;
        if (FAILED(client->GetBufferSize(&capacity))) return;
        if (FAILED(client->GetService(__uuidof(IAudioRenderClient), render.put_void()))) return;

        double phase = 0;
        const auto fill = [&] {
            UINT32 padding = 0;
            BYTE* data = nullptr;
            if (FAILED(client->GetCurrentPadding(&padding)) || padding >= capacity) return;
            const UINT32 free = capacity - padding;
            if (FAILED(render->GetBuffer(free, &data))) return;
            auto* out = reinterpret_cast<float*>(data);
            for (UINT32 i = 0; i < free; ++i) {
                out[i * 2] = out[i * 2 + 1] = kAmplitude * static_cast<float>(std::sin(phase));
                phase += 2.0 * 3.14159265358979323846 * 440.0 / 48'000.0;
            }
            render->ReleaseBuffer(free, 0);
        };
        fill();
        if (FAILED(client->Start())) return;
        playing_ = true;
        ::SetEvent(ready_.get());
        while (::WaitForSingleObject(stop_.get(), 20) == WAIT_TIMEOUT) fill();
        client->Stop();
    }

    UniqueEvent ready_ = makeEvent(true);
    UniqueEvent stop_ = makeEvent(true);
    std::atomic<bool> playing_{false};
    std::thread thread_;
};

struct StreamStats {
    std::atomic<std::uint64_t> frames{0};
    std::atomic<bool> timely{true};
    std::atomic<bool> failed{false};
    std::atomic<float> peak{0};

    WasapiStream::Sink sink() {
        return [this](const float* stereo, std::size_t count, Ticks time) {
            frames += count;
            if (std::llabs(now() - time) > 2 * kTicksPerSecond) timely = false;
            float high = peak;
            for (std::size_t i = 0; i < count * 2; ++i) high = std::max(high, std::fabs(stereo[i]));
            peak = high;
        };
    }
    WasapiStream::Failed failure() {
        return [this](Error) { failed = true; };
    }
};

}  // namespace

TEST(audio_converter_pcm16_mono_resample) {
    auto converter = StereoConverter::create(pcmFormat(WAVE_FORMAT_PCM, 1, 44'100, 16));
    REQUIRE(converter.has_value());
    CHECK_EQ(converter->sourceRate(), 44'100);
    const std::vector<std::int16_t> input(441, 16'384);  // 10 мс, половина шкалы
    std::vector<float> out;
    std::size_t total = 0;
    bool constant = true;
    for (int block = 0; block < 100; ++block) {
        const double shift = converter->convert(reinterpret_cast<const BYTE*>(input.data()), input.size(), out);
        CHECK(shift <= 0 && shift > -1.0 / 44'100);
        total += out.size() / 2;
        for (const float value : out) constant = constant && std::fabs(value - 0.5f) < 0.001f;
    }
    CHECK(constant);
    CHECK_NEAR(total, 48'000, 2);
    converter->convert(nullptr, 441, out);  // тишина
    CHECK(!out.empty() && out.back() == 0.0f);
}

TEST(audio_converter_surround_downmix) {
    WAVEFORMATEXTENSIBLE format{};
    format.Format = pcmFormat(WAVE_FORMAT_EXTENSIBLE, 6, 48'000, 32);
    format.Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
    format.Samples.wValidBitsPerSample = 32;
    format.dwChannelMask = 0x3F;  // FL FR FC LFE BL BR
    format.SubFormat = GUID{WAVE_FORMAT_IEEE_FLOAT, 0, 0x10, {0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71}};
    auto converter = StereoConverter::create(format.Format);
    REQUIRE(converter.has_value());
    const float frame[6] = {0.1f, 0.2f, 0.3f, 0.9f, 0.05f, 0.06f};
    std::vector<float> out;
    converter->convert(reinterpret_cast<const BYTE*>(frame), 1, out);
    REQUIRE(out.size() == 2);
    CHECK_NEAR(out[0], 0.1 + (0.3 + 0.05) * 0.70710678, 0.0001);
    CHECK_NEAR(out[1], 0.2 + (0.3 + 0.06) * 0.70710678, 0.0001);
}

TEST(audio_converter_formats) {
    CHECK(!StereoConverter::create(pcmFormat(WAVE_FORMAT_PCM, 2, 48'000, 8)).has_value());
    CHECK(!StereoConverter::create(pcmFormat(WAVE_FORMAT_PCM, 0, 48'000, 16)).has_value());
    auto packed = StereoConverter::create(pcmFormat(WAVE_FORMAT_PCM, 2, 48'000, 24));
    REQUIRE(packed.has_value());
    const BYTE frame[6] = {0, 0, 0x40, 0, 0, 0xC0};  // +0.5 и -0.5
    std::vector<float> out;
    packed->convert(frame, 1, out);
    REQUIRE(out.size() == 2);
    CHECK_NEAR(out[0], 0.5, 0.0001);
    CHECK_NEAR(out[1], -0.5, 0.0001);
}

TEST(audio_device_list) {
    for (const AudioFlow flow : {AudioFlow::Output, AudioFlow::Input}) {
        std::set<std::string> ids;
        int defaults = 0;
        for (const AudioDevice& device : audioDevices(flow)) {
            CHECK(!device.id.empty());
            CHECK(ids.insert(device.id).second);
            defaults += device.isDefault ? 1 : 0;
        }
        CHECK(defaults <= 1);
    }
    const MicrophoneAccess access = microphoneAccess();
    CHECK(access == MicrophoneAccess::Allowed || access == MicrophoneAccess::Denied ||
          access == MicrophoneAccess::Unknown);
}

TEST(audio_device_watcher) {
    const auto watcher = AudioDeviceWatcher::create([] {});
    if (!watcher) std::printf("  ПРОПУСК: уведомления об устройствах недоступны\n");
}

TEST(audio_unknown_device) {
    std::atomic<bool> called{false};
    const auto capture =
        AudioCapture::start(AudioFlow::Output, "{0.0.0.00000000}.{00000000-0000-0000-0000-000000000000}",
                            std::make_shared<AudioLane>(), [&called](Error) { called = true; });
    CHECK(!capture);
    CHECK(capture.error().code == ErrorCode::AudioDeviceMissing || capture.error().code == ErrorCode::AudioFailed);
    CHECK(!called);
    CHECK_EQ(AudioCapture::start(AudioFlow::Output, "", nullptr, {}).error().code, ErrorCode::InvalidArgument);
}

TEST(audio_loopback_tone) {
    if (audioDevices(AudioFlow::Output).empty()) {
        std::printf("  ПРОПУСК: нет устройства вывода\n");
        return;
    }
    auto lane = std::make_shared<AudioLane>();
    lane->setEnabled(true, 0);

    std::atomic<bool> lost{false};
    auto capture = AudioCapture::start(AudioFlow::Output, "", lane, [&lost](Error) { lost = true; });
    if (!capture) {
        std::printf("  ПРОПУСК: loopback не запускается, код %d, 0x%08X\n", static_cast<int>(capture.error().code),
                    static_cast<unsigned>(capture.error().native));
        return;
    }
    CHECK(!(*capture)->deviceId().empty());

    StreamStats stats;
    auto stream = WasapiStream::open(AudioFlow::Output, "", stats.sink(), stats.failure());
    CHECK(stream);
    auto probe = AudioProbe::start(AudioFlow::Output, "", 1.0f);
    CHECK(probe);

    // Шкала начинается после открытия устройств: время их запуска не занимает место в буфере.
    Timeline timeline;
    timeline.start(now());
    lane->setTimeline(timeline);

    float probePeak = 0;
    {
        const TonePlayer tone;
        if (!tone.playing()) {
            std::printf("  ПРОПУСК: не удалось воспроизвести сигнал\n");
            return;
        }
        for (int i = 0; i < 12; ++i) {
            ::Sleep(100);
            if (probe) probePeak = std::max(probePeak, (*probe)->level().peak);
        }
        CHECK(lane->level(now()).rms > 0.02f);
    }
    ::Sleep(200);
    CHECK(!lost);
    CHECK(!stats.failed);
    CHECK(stats.timely);
    CHECK(stats.frames > 24'000);
    CHECK(stats.peak > 0.05f);
    CHECK(probePeak > 0.05f);

    // Звук лежит на шкале ролика: в первых трёх секундах есть сигнал около заданной амплитуды.
    std::vector<float> mixed(144'000 * 2, 0.0f);
    lane->mixInto(0, mixed.data(), 144'000);
    float peak = 0;
    std::size_t loud = 0;
    for (const float value : mixed) {
        peak = std::max(peak, std::fabs(value));
        if (std::fabs(value) > 0.05f) ++loud;
    }
    CHECK(peak > 0.05f);
    CHECK(loud > 48'000);  // около четверти секунды тона в обоих каналах
}

TEST(audio_input_stream) {
    if (audioDevices(AudioFlow::Input).empty()) {
        std::printf("  ПРОПУСК: нет устройства ввода\n");
        return;
    }
    if (microphoneAccess() == MicrophoneAccess::Denied) {
        std::printf("  ПРОПУСК: доступ к микрофону запрещён в Windows\n");
        return;
    }
    StreamStats stats;
    auto stream = WasapiStream::open(AudioFlow::Input, "", stats.sink(), stats.failure());
    if (!stream) {
        std::printf("  ПРОПУСК: микрофон не открывается, код %d, 0x%08X\n", static_cast<int>(stream.error().code),
                    static_cast<unsigned>(stream.error().native));
        return;
    }
    CHECK(!(*stream)->deviceId().empty());
    ::Sleep(700);
    CHECK(!stats.failed);
    CHECK(stats.frames > 4'800);
    CHECK(stats.timely);

    const Ticks before = now();
    stream.value().reset();  // остановка дожидается потока и не тянется
    CHECK(now() - before < 2 * kTicksPerSecond);
}
