#include "pch.h"
#include "settings_audio_channel.h"

#include <algorithm>
#include <cmath>

#include "../../engine/platform/shell.h"
#include "../model/messages.h"

namespace sk::prefs {
namespace {

using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;

struct Started {
    std::unique_ptr<AudioProbe> probe;
    Error error;
};

// Пробу пускают до записи и на паузе: тогда уровень больше нигде не виден.
bool probeAllowed() {
    const AppState& state = app().state();
    if (state.mode == PanelMode::Ready) return !state.preparing;
    return state.mode == PanelMode::Paused || state.mode == PanelMode::Attention;
}

std::wstring_view blockedHint() {
    switch (app().state().mode) {
    case PanelMode::Recording: return L"Во время записи уровень включённого канала виден на панели";
    case PanelMode::Saving: return L"Идёт сохранение: проверка недоступна";
    default: return L"Запись начинается: проверка недоступна";
    }
}

}  // namespace

const std::string& AudioChannel::chosenDevice() const {
    const AudioSettings& audio = app().settings().audio;
    return output() ? audio.outputDevice : audio.inputDevice;
}

float AudioChannel::gain() const {
    const AudioSettings& audio = app().settings().audio;
    return output() ? audio.outputGain : audio.inputGain;
}

void AudioChannel::build(Form& form) {
    const bool out = output();
    const std::wstring prefix = out ? L"SettingsSpeaker" : L"SettingsMicrophone";
    const Command command = out ? Command::ToggleSpeaker : Command::ToggleMicrophone;
    form.heading(out ? L"Звук компьютера" : L"Микрофон");
    const std::wstring toggleId = prefix + L"Record";
    form.toggle({.title = out ? L"Записывать звук компьютера" : L"Записывать микрофон", .id = toggleId,
                 .hint = out ? L"Всё, что слышно в наушниках или колонках" : L""},
                [out] { return out ? app().state().speaker : app().state().microphone; },
                [command](bool) { app().execute(command); });

    devices_ = ComboBox();
    devices_.MinWidth(260);
    devices_.MaxWidth(460);  // имя устройства с именем драйвера
    devices_.MinHeight(36);
    devices_.IsEnabled(false);
    const std::wstring deviceId = prefix + L"Device";
    form.row({.title = L"Устройство", .id = deviceId, .spoken = out ? L"Устройство вывода" : L"Устройство ввода"},
             devices_, true);
    devices_.SelectionChanged([weak = weak_from_this()](auto&&, auto&&) {
        const auto self = weak.lock();
        if (!self || Form::refreshing()) return;
        const int index = self->devices_.SelectedIndex();
        if (index < 0 || index >= static_cast<int>(self->ids_.size())) return;
        const std::string id = self->ids_[static_cast<std::size_t>(index)];
        if (id == self->chosenDevice()) return;
        const bool restart = self->probe_ || self->starting_;
        self->stopProbe();
        if (self->output()) app().selectOutputDevice(id);
        else app().selectInputDevice(id);
        if (restart) self->startProbe();
    });
    missing_ = form.warning();

    const std::wstring gainId = prefix + L"Gain";
    const std::wstring gainTitle = out ? L"Громкость звука компьютера в записи" : L"Громкость микрофона в записи";
    const AudioFlow flow = flow_;
    form.slider({.title = L"Громкость в записи", .id = gainId, .spoken = gainTitle}, {0, 200, 5, L"%"},
                [out] {
                    const AudioSettings& audio = app().settings().audio;
                    return std::round(static_cast<double>(out ? audio.outputGain : audio.inputGain) * 100);
                },
                [flow](double percent) { app().setGain(flow, static_cast<float>(percent / 100)); });

    auto check = line(12);
    probeButton_ = action(Icon::AudioLevel, L"Проверить", prefix + L"Check", [weak = weak_from_this()] {
        if (const auto self = weak.lock()) self->toggleProbe();
    });
    meter_ = ProgressBar();
    meter_.Minimum(0);
    meter_.Maximum(1);
    meter_.Width(180);
    meter_.HorizontalAlignment(HorizontalAlignment::Left);
    meter_.VerticalAlignment(VerticalAlignment::Center);
    setId(meter_, prefix + L"Level");
    Automation::AutomationProperties::SetName(meter_, out ? L"Уровень звука компьютера" : L"Уровень микрофона");
    status_ = ui::text(L"", L"SkCaption");
    status_.VerticalAlignment(VerticalAlignment::Center);
    status_.Width(200);  // постоянная ширина: ряд не перестраивается от смены текста
    status_.HorizontalAlignment(HorizontalAlignment::Left);
    check.Children().Append(probeButton_);
    check.Children().Append(meter_);
    check.Children().Append(status_);
    form.add(wrapping(check));
    problem_ = form.warning();

    if (!out) {
        access_ = column(8);
        access_.Children().Append(ui::text(L"Доступ к микрофону закрыт в параметрах Windows."));
        auto allow = action(Icon::ExternalLink, L"Разрешить в Windows", L"SettingsMicrophoneAllow",
                            [] { openSettingsUri(L"ms-settings:privacy-microphone"); });
        allow.HorizontalAlignment(HorizontalAlignment::Left);
        access_.Children().Append(allow);
        setVisible(access_, false);
        form.join(access_);
    }
    showLevel(0, L"", false);
}

void AudioChannel::setDevices(std::vector<AudioDevice> devices) {
    list_ = std::move(devices);
    listed_ = true;
    fillDevices();
}

void AudioChannel::fillDevices() {
    if (!listed_) return;
    std::vector<std::string> ids{""};
    std::vector<std::wstring> names{L"По умолчанию"};
    for (const AudioDevice& device : list_) {
        if (device.isDefault) names.front() = L"По умолчанию: " + device.name;
        ids.push_back(device.id);
        names.push_back(device.name);
    }
    const std::string chosen = chosenDevice();
    auto found = std::find(ids.begin(), ids.end(), chosen);
    const bool gone = found == ids.end();
    if (gone) {
        ids.push_back(chosen);
        names.push_back(L"Недоступно");
        found = ids.end() - 1;
    }
    const int index = static_cast<int>(found - ids.begin());
    ids_ = std::move(ids);
    Form::quietly([&] {
        if (names != names_) {
            devices_.Items().Clear();
            for (const auto& name : names) devices_.Items().Append(winrt::box_value(winrt::hstring{name}));
            names_ = names;
        }
        if (devices_.SelectedIndex() != index) devices_.SelectedIndex(index);
    });
    devices_.IsEnabled(true);
    missing_.show(gone ? L"Выбранное устройство отключено. Выберите другое." : L"");
}

void AudioChannel::showAccess(bool denied) {
    if (!access_) return;
    setVisible(access_, denied);
    if (denied) stopProbe();
}

void AudioChannel::sync() {
    fillDevices();
    const bool allowed = probeAllowed();
    // Проба с паузы не переживает паузу, даже если запись оборвалась сразу в готовность.
    if (!allowed || (app().state().mode == PanelMode::Ready) != probeReady_) stopProbe();
    if (!allowed) showLevel(0, blockedHint(), false);
    else if (!probeButton_.IsEnabled()) showLevel(0, L"", false);
    probeButton_.IsEnabled(allowed);
}

void AudioChannel::toggleProbe() {
    if (probe_) {
        stopProbe();
        return;
    }
    startProbe();
}

void AudioChannel::startProbe() {
    if (!probeAllowed() || starting_) return;
    starting_ = true;
    probeReady_ = app().state().mode == PanelMode::Ready;
    const int generation = ++generation_;
    // Кнопка остаётся доступной: у отключённой фокус ушёл бы на соседний переключатель. Повтор отсекает starting_.
    problem_.show(L"");
    showLevel(0, L"Подключаем устройство…", false);
    const auto result = std::make_shared<Started>();
    app().background(
        [result, flow = flow_, id = chosenDevice()] {
            // Громкость применяется при показе, поэтому движение ползунка не требует новой пробы.
            auto started = AudioProbe::start(flow, id, 1.0f);
            if (started) result->probe = std::move(started).value();
            else result->error = started.error();
        },
        [weak = weak_from_this(), result, generation] {
            const auto self = weak.lock();
            if (!self || generation != self->generation_) return;  // проба остановлена, пока запускалась
            self->starting_ = false;
            if (!result->probe) {
                self->showLevel(0, L"", false);
                if (result->error.code == ErrorCode::AudioAccessDenied) self->showAccess(true);
                self->problem_.show(errorText(result->error) + L".");
                return;
            }
            self->probe_ = std::move(result->probe);
            self->showProbeButton(true);
            if (!self->timer_) {
                self->timer_ = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread().CreateTimer();
                self->timer_.Interval(std::chrono::milliseconds(80));
                self->timer_.Tick([inner = self->weak_from_this()](auto&&, auto&&) {
                    if (const auto owner = inner.lock()) owner->tick();
                });
            }
            self->timer_.Start();
        });
}

void AudioChannel::stopProbe() {
    const bool was = probe_ || starting_;
    ++generation_;
    starting_ = false;
    if (timer_) timer_.Stop();
    probe_.reset();
    if (!was) return;
    showProbeButton(false);
    probeButton_.IsEnabled(probeAllowed());
    showLevel(0, L"", false);
}

void AudioChannel::tick() {
    if (!probe_) return;
    const AudioLevel level = probe_->level();
    const float loud = level.peak * gain();
    // Логарифмическая шкала от −60 дБ: тихая речь тоже заметна.
    const float value = loud > 0.001f ? std::clamp((20.0f * std::log10(loud) + 60.0f) / 60.0f, 0.0f, 1.0f) : 0.0f;
    const bool peak = loud >= 0.99f || level.clipped;
    showLevel(value, peak ? L"Перегрузка: убавьте громкость" : value > 0.0f ? L"Сигнал есть" : L"Тишина", peak);
}

void AudioChannel::showProbeButton(bool running) {
    const wchar_t* title = running ? L"Остановить" : L"Проверить";
    probeButton_.Content(ui::iconLabel(running ? Icon::Stop : Icon::AudioLevel, title));
    ui::describeElement(probeButton_, std::wstring(title) + (output() ? L" проверку звука компьютера"
                                                                      : L" проверку микрофона"));
}

void AudioChannel::showLevel(float value, std::wstring_view status, bool peak) {
    meter_.Value(value);
    if (peak != peak_) {
        peak_ = peak;
        if (peak) meter_.Foreground(ui::brush(meter_, L"SkMeterPeakBrush"));
        else meter_.ClearValue(Control::ForegroundProperty());
    }
    if (status_.Text() != status) status_.Text(winrt::hstring{status});
}

}  // namespace sk::prefs
