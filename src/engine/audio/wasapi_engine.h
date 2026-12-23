#pragma once
// Внутреннее: интерфейсы WASAPI одного устройства. Создаются, используются и освобождаются
// в одном потоке.
#include "../platform/win.h"  // раньше системных заголовков: NOMINMAX

#include <audioclient.h>

#include <optional>
#include <string>
#include <vector>

#include "pcm_convert.h"
#include "wasapi_common.h"
#include "wasapi_stream.h"

namespace sk {

class WasapiEngine {
public:
    WasapiEngine() = default;
    ~WasapiEngine();
    WasapiEngine(const WasapiEngine&) = delete;
    WasapiEngine& operator=(const WasapiEngine&) = delete;

    Error start(AudioFlow flow, const std::string& deviceId);
    // Крутится до сигнала stop (пустая ошибка) или отказа устройства.
    Error loop(HANDLE stop, const WasapiStream::Sink& sink);
    const std::string& id() const { return id_; }

private:
    Error activate(winrt::com_ptr<IAudioClient>& client) const;
    Error initialize(bool loopback);
    void startSilence();
    void feedSilence();
    Error drain(const WasapiStream::Sink& sink);

    winrt::com_ptr<IMMDevice> device_;
    winrt::com_ptr<IAudioClient> client_;
    winrt::com_ptr<IAudioCaptureClient> capture_;
    winrt::com_ptr<IAudioClient> silenceClient_;
    winrt::com_ptr<IAudioRenderClient> silence_;
    UINT32 silenceFrames_ = 0;
    UniqueEvent audioReady_;
    std::optional<StereoConverter> converter_;
    std::vector<float> block_;
    std::string id_;
};

}  // namespace sk
