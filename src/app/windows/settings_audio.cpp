#include "pch.h"
#include "settings_audio_channel.h"
#include "settings_sections.h"

namespace sk::prefs {
namespace {

struct Found {
    std::vector<AudioDevice> output;
    std::vector<AudioDevice> input;
    bool denied = false;
};

class AudioSection final : public Section, public std::enable_shared_from_this<AudioSection> {
public:
    explicit AudioSection(mux::Controls::StackPanel host) : form_(std::move(host)) {}

    void build() {
        output_->build(form_);
        input_->build(form_);
        form_.heading(L"Между записями");
        form_.toggle({.title = L"Запоминать микрофон", .id = L"SettingsRememberMicrophone",
                      .hint = L"Иначе микрофон выключается после записи"},
                     [] { return app().settings().audio.rememberMicrophone; },
                     [](bool on) {
                         app().updateSettings([on](Settings& s) {
                             s.audio.rememberMicrophone = on;
                             s.audio.microphone = on && app().state().microphone;
                         });
                     });
        form_.note(L"Наушники уменьшают эхо в записи.");
    }

    void changed(AppChange) override {
        form_.refresh();
        output_->sync();
        input_->sync();
    }

    void shown() override {
        if (!watcher_) {
            watcher_ = AudioDeviceWatcher::create([weak = weak_from_this()] {
                app().post([weak] {
                    const auto self = weak.lock();
                    if (self && self->watcher_) self->enumerate();
                });
            });
        }
        output_->sync();
        input_->sync();
        enumerate();
    }

    void hidden() override {
        watcher_.reset();
        ++generation_;
        output_->stopProbe();
        input_->stopProbe();
    }

    // Разрешение могли выдать в параметрах Windows и вернуться в это окно.
    void activated() override { enumerate(); }

private:
    void enumerate() {
        const int generation = ++generation_;
        const auto found = std::make_shared<Found>();
        app().background(
            [found] {
                found->output = audioDevices(AudioFlow::Output);
                found->input = audioDevices(AudioFlow::Input);
                found->denied = microphoneAccess() == MicrophoneAccess::Denied;
            },
            [weak = weak_from_this(), found, generation] {
                const auto self = weak.lock();
                if (!self || generation != self->generation_) return;
                self->output_->setDevices(std::move(found->output));
                self->input_->setDevices(std::move(found->input));
                self->input_->showAccess(found->denied);
            });
    }

    Form form_;
    std::shared_ptr<AudioChannel> output_ = std::make_shared<AudioChannel>(AudioFlow::Output);
    std::shared_ptr<AudioChannel> input_ = std::make_shared<AudioChannel>(AudioFlow::Input);
    std::unique_ptr<AudioDeviceWatcher> watcher_;
    int generation_ = 0;
};

}  // namespace

std::shared_ptr<Section> makeAudioSection(const SectionContext& context) {
    auto section = std::make_shared<AudioSection>(context.host);
    section->build();
    return section;
}

}  // namespace sk::prefs
