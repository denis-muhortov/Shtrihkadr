#pragma once
// Внутреннее: один поток захвата WASAPI со своим потоком Windows. Им пользуются запись и проверка уровня.
#include <functional>
#include <memory>
#include <string>
#include <thread>

#include "../../core/base/time.h"
#include "audio_devices.h"

namespace sk {

class WasapiStream {
public:
    // Стерео float 48 кГц; captureTime — время первого кадра на шкале now().
    using Sink = std::function<void(const float* stereo, std::size_t frames, Ticks captureTime)>;
    using Failed = std::function<void(Error)>;  // не более одного раза, из потока захвата

    static Result<std::unique_ptr<WasapiStream>> open(AudioFlow flow, const std::string& deviceId, Sink sink,
                                                      Failed failed);
    ~WasapiStream();
    WasapiStream(const WasapiStream&) = delete;
    WasapiStream& operator=(const WasapiStream&) = delete;

    const std::string& deviceId() const;

private:
    struct Shared;
    explicit WasapiStream(std::shared_ptr<Shared> shared);
    static void run(const std::shared_ptr<Shared>& shared);

    std::shared_ptr<Shared> shared_;
    std::thread thread_;
};

}  // namespace sk
