#pragma once
#include <functional>
#include <memory>
#include <string>

#include "../../core/audio/audio_lane.h"
#include "audio_devices.h"

namespace sk {

// Поток одного устройства: WASAPI shared, float 48 кГц стерео с автоматическим преобразованием.
// Output — loopback выбранных колонок или наушников, Input — микрофон.
// Устройство фиксируется при запуске. При потере другое не подставляется: приходит callback,
// а на шкале ролика остаётся тишина.
class AudioCapture {
public:
    using Failed = std::function<void(Error)>;  // AudioDeviceLost, AudioAccessDenied, AudioFailed

    // deviceId пустой — устройство по умолчанию на момент запуска.
    static Result<std::unique_ptr<AudioCapture>> start(AudioFlow flow, const std::string& deviceId,
                                                       std::shared_ptr<AudioLane> lane, Failed failed);
    virtual ~AudioCapture() = default;  // останавливает поток и дожидается его
    virtual std::string deviceId() const = 0;
};

// Проверка уровня по явной команде в настройках: ничего не пишет на диск.
class AudioProbe {
public:
    static Result<std::unique_ptr<AudioProbe>> start(AudioFlow flow, const std::string& deviceId, float gain);
    virtual ~AudioProbe() = default;
    virtual AudioLevel level() const = 0;
};

}  // namespace sk
