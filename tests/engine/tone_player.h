#pragma once
// Тон для тестов звука: играет в устройство вывода по умолчанию, поэтому слышен и захвату динамика.
#include "../../src/engine/platform/win.h"  // первым: NOMINMAX до системных заголовков

#include <audioclient.h>
#include <mmdeviceapi.h>

#include <atomic>
#include <cmath>
#include <thread>

namespace sktest {

using sk::ComScope;
using sk::makeEvent;
using sk::UniqueEvent;

inline constexpr float kAmplitude = 0.3f;

inline WAVEFORMATEX pcmFormat(WORD tag, WORD channels, DWORD rate, WORD bits) {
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
    // Сколько раз буфер успел опустеть: тогда тишина была в самом устройстве, а не потерялась при записи.
    int underruns() const { return underruns_; }

private:
    void run() {
        const ComScope com;
        // Источник обязан играть ровно и на занятом процессоре: проверяется запись, а не он.
        ::SetThreadPriority(::GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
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
        if (FAILED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 10'000'000, 0, &format, nullptr))) return;
        UINT32 capacity = 0;
        if (FAILED(client->GetBufferSize(&capacity))) return;
        if (FAILED(client->GetService(__uuidof(IAudioRenderClient), render.put_void()))) return;

        double phase = 0;
        const auto fill = [&] {
            UINT32 padding = 0;
            BYTE* data = nullptr;
            if (FAILED(client->GetCurrentPadding(&padding)) || padding >= capacity) return;
            if (playing_ && padding == 0) ++underruns_;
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
    std::atomic<int> underruns_{0};
    std::thread thread_;
};

}  // namespace sktest
