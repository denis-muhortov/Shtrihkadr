#include "../../engine/platform/shell.h"
#include "app_core.h"

namespace sk {
namespace {

constexpr int kNoticeMs = 6000;

}  // namespace

void AppCore::toggleMicrophone() {
    if (state_.microphone) {
        setMicrophone(false);
        return;
    }
    if (microphoneAccess() == MicrophoneAccess::Denied) {
        CardContent card;
        card.kind = CardKind::Attention;
        card.tag = "microphone";
        card.title = L"Микрофон закрыт для программ";
        card.text = L"Разрешите классическим приложениям доступ к микрофону в параметрах Windows.";
        card.actions.push_back({L"Разрешить в Windows", Icon::ExternalLink,
                                [] { openSettingsUri(L"ms-settings:privacy-microphone"); }, true, true});
        card.actions.push_back({L"Продолжить без микрофона", Icon::MicrophoneOff, {}});
        windows_->showCard(std::move(card));
        return;
    }
    if (audioDevices(AudioFlow::Input).empty()) {
        CardContent card;
        card.kind = CardKind::Attention;
        card.tag = "microphone";
        card.title = L"Микрофон не найден";
        card.text = L"Подключите микрофон или гарнитуру и попробуйте ещё раз.";
        card.autoHideMs = kNoticeMs;
        windows_->showCard(std::move(card));
        return;
    }
    windows_->closeCard("microphone");
    setMicrophone(true);
}

void AppCore::toggleSpeaker() {
    if (state_.speaker) {
        setSpeaker(false);
        return;
    }
    setSpeaker(true);
    noticeWindowAudio();
}

// Источник — одно окно, а слышно будет всё. Предупреждение нужно и когда звук включили раньше выбора окна.
void AppCore::noticeWindowAudio() {
    if (!state_.speaker || !state_.source || state_.source->target.kind != TargetKind::Window ||
        settings_.audio.windowAudioNoticeShown)
        return;
    updateSettings([](Settings& s) { s.audio.windowAudioNoticeShown = true; });
    CardContent card;
    card.tag = "speaker";
    card.title = L"Звук всего компьютера";
    card.text = L"Будет слышно всё, что играет в этих наушниках или колонках, а не только выбранное окно.";
    card.actions.push_back({L"Понятно", Icon::Check, {}, true});
    card.actions.push_back({L"Выключить звук", Icon::SpeakerOff, [this] { setSpeaker(false); }});
    windows_->showCard(std::move(card));
}

void AppCore::setMicrophone(bool on) {
    if (active() && recorder_) recorder_->setMicrophone(on);
    state_.microphone = on;
    updateSettings([on](Settings& s) { s.audio.microphone = s.audio.rememberMicrophone && on; });
    notify(AppChange::Audio);
}

void AppCore::setSpeaker(bool on) {
    if (active() && recorder_) recorder_->setSpeaker(on);
    state_.speaker = on;
    updateSettings([on](Settings& s) { s.audio.speaker = on; });
    notify(AppChange::Audio);
}

void AppCore::selectInputDevice(const std::string& id) {
    updateSettings([&id](Settings& s) { s.audio.inputDevice = id; });
    if (recorder_) recorder_->setInputDevice(id);
}

void AppCore::selectOutputDevice(const std::string& id) {
    updateSettings([&id](Settings& s) { s.audio.outputDevice = id; });
    if (recorder_) recorder_->setOutputDevice(id);
}

void AppCore::setGain(AudioFlow flow, float gain) {
    updateSettings([flow, gain](Settings& s) {
        (flow == AudioFlow::Output ? s.audio.outputGain : s.audio.inputGain) = gain;
    });
    if (recorder_) recorder_->setGain(settings_.audio.outputGain, settings_.audio.inputGain);
}

}  // namespace sk
