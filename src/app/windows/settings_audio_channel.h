#pragma once
#include <winrt/Microsoft.UI.Dispatching.h>

#include <memory>
#include <string>
#include <vector>

#include "../../engine/audio/audio_capture.h"
#include "../model/app_controller.h"
#include "settings_rows.h"

namespace sk::prefs {

// Один канал звука: запись вкл./выкл., устройство, громкость и явная проверка уровня.
class AudioChannel : public std::enable_shared_from_this<AudioChannel> {
public:
    explicit AudioChannel(AudioFlow flow) : flow_(flow) {}

    void build(Form& form);
    void setDevices(std::vector<AudioDevice> devices);
    void showAccess(bool denied);  // только микрофон
    void sync();                   // состояние приложения изменилось
    void stopProbe();

private:
    bool output() const { return flow_ == AudioFlow::Output; }
    const std::string& chosenDevice() const;
    float gain() const;
    void fillDevices();
    void toggleProbe();
    void startProbe();
    void tick();
    void showProbeButton(bool running);
    void showLevel(float value, std::wstring_view status, bool peak);

    AudioFlow flow_;
    winrt::Microsoft::UI::Xaml::Controls::ComboBox devices_{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Button probeButton_{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::ProgressBar meter_{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock status_{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::StackPanel access_{nullptr};
    winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer timer_{nullptr};
    Warning missing_;
    Warning problem_;
    std::vector<AudioDevice> list_;
    std::vector<std::string> ids_;      // по строкам списка; пустая строка — по умолчанию
    std::vector<std::wstring> names_;
    std::unique_ptr<AudioProbe> probe_;
    bool listed_ = false;
    bool starting_ = false;
    bool probeReady_ = true;            // проба запущена в готовности, а не на паузе
    bool peak_ = false;
    int generation_ = 0;                // ответ старой пробы отбрасывается
};

}  // namespace sk::prefs
