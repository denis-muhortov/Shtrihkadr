#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "../platform/win.h"

namespace sk {

enum class AudioFlow : std::uint8_t { Output, Input };

struct AudioDevice {
    std::string id;         // идентификатор конечной точки
    std::wstring name;
    bool isDefault = false;
};

std::vector<AudioDevice> audioDevices(AudioFlow flow);
// Идентификатор устройства по умолчанию на сейчас; пусто — устройства нет.
std::string defaultAudioDevice(AudioFlow flow);

// Изменения списка устройств. Callback приходит из потока COM; в нём нельзя блокироваться.
class AudioDeviceWatcher {
public:
    static std::unique_ptr<AudioDeviceWatcher> create(std::function<void()> changed);
    virtual ~AudioDeviceWatcher() = default;
};

// Разрешён ли микрофон классическим приложениям в параметрах конфиденциальности Windows.
enum class MicrophoneAccess : std::uint8_t { Allowed, Denied, Unknown };
MicrophoneAccess microphoneAccess();

}  // namespace sk
