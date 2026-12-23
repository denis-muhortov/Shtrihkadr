#pragma once
#include <functional>
#include <memory>

#include "../model/app_controller.h"
#include "settings_rows.h"

namespace sk::prefs {

// Один раздел настроек. Строится при первом открытии в переданной панели.
class Section {
public:
    virtual ~Section() = default;
    virtual void changed(AppChange change) = 0;  // Tick сюда не приходит
    virtual void shown() {}                      // раздел на экране
    virtual void hidden() {}                     // ушли с раздела или закрыли окно
    virtual void activated() {}                  // окно снова активно
    virtual void deactivated() {}                // окно потеряло активность
};

struct SectionContext {
    mux::Controls::StackPanel host{nullptr};
    HWND window = nullptr;                           // владелец системных диалогов
    mux::FrameworkElement root{nullptr};             // корень окна для ContentDialog и темы
    std::function<void(SettingsSection)> open;       // перейти в другой раздел
};

// Раздел только из строк: всё обновление делает Form.
class FormSection : public Section {
public:
    explicit FormSection(mux::Controls::StackPanel host) : form_(std::move(host)) {}
    void changed(AppChange) override { form_.refresh(); }
    Form& form() { return form_; }

private:
    Form form_;
};

std::shared_ptr<Section> makeGeneralSection(const SectionContext& context);
std::shared_ptr<Section> makeStorageSection(const SectionContext& context);
std::shared_ptr<Section> makeRecordingSection(const SectionContext& context);
std::shared_ptr<Section> makeAudioSection(const SectionContext& context);
std::shared_ptr<Section> makeShotsSection(const SectionContext& context);
std::shared_ptr<Section> makeLookSection(const SectionContext& context);
std::shared_ptr<Section> makeKeysSection(const SectionContext& context);
std::shared_ptr<Section> makeDataSection(const SectionContext& context);

}  // namespace sk::prefs
