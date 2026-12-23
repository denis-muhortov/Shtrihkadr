#include "pch.h"
#include "settings_sections.h"

#include <cmath>

#include "../../core/files/disk_budget.h"
#include "../../engine/capture/capture_border.h"
#include "../../engine/capture/capture_target.h"
#include "../../engine/platform/shell.h"
#include "../model/messages.h"

namespace sk::prefs {
namespace {

using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;

// Оценка по выбранному источнику, без него — по кадру 1920 × 1080.
std::wstring estimate() {
    const VideoSettings& video = app().settings().video;
    SizeI source{1920, 1080};
    if (const auto& chosen = app().state().source) {
        const SizeI size = inspectTarget(chosen->target).geometry.size;
        if (!size.empty()) source = size;
    }
    EncodeProfile profile;
    profile.frame = computeOutput(source, video.size).frame;
    profile.fps = video.fps;
    profile.videoBitrate = videoBitrate(profile.frame, video.fps, video.quality);
    const auto megabytes = std::llround(static_cast<double>(diskBudget(profile).bytesPerSecond) * 60 / 1e6);
    return L"≈ " + std::to_wstring(megabytes) + L" МБ в минуту для кадра " + sizeText(profile.frame);
}

// О жёлтой рамке Windows рассказывает, только если она появится: ответ читается в фоне при каждом показе.
class RecordingSection final : public FormSection, public std::enable_shared_from_this<RecordingSection> {
public:
    using FormSection::FormSection;

    void buildBorder() {
        border_ = form().warning();
        allow_ = action(Icon::ExternalLink, L"Разрешить в Windows", L"SettingsBorderAllow",
                        [] { openSettingsUri(L"ms-settings:privacy-graphicscapturewithoutborder"); });
        allow_.HorizontalAlignment(HorizontalAlignment::Left);
        setVisible(allow_, false);
        form().add(allow_);
    }
    void shown() override { readBorder(); }
    void activated() override { readBorder(); }

private:
    void readBorder() {
        const auto found = std::make_shared<CaptureBorder>(CaptureBorder::Hidden);
        app().background([found] { *found = captureBorder(); },
                         [weak = weak_from_this(), found] {
                             if (const auto self = weak.lock()) self->showBorder(*found);
                         });
    }

    void showBorder(CaptureBorder border) {
        constexpr const wchar_t* kDenied =
            L"Windows рисует вокруг источника жёлтую рамку: убирать её программам запрещено. "
            L"Рамка видна и в записи экрана.";
        constexpr const wchar_t* kAlways =
            L"Эта версия Windows рисует вокруг источника жёлтую рамку. Убрать её нельзя, она видна и в записи экрана.";
        border_.show(border == CaptureBorder::Denied ? kDenied : border == CaptureBorder::Always ? kAlways : L"");
        setVisible(allow_, border == CaptureBorder::Denied);
    }

    Warning border_;
    Button allow_{nullptr};
};

}  // namespace

std::shared_ptr<Section> makeRecordingSection(const SectionContext& context) {
    auto section = std::make_shared<RecordingSection>(context.host);
    Form& form = section->form();
    form.note(L"Изменения применяются со следующей записи.");
    form.combo({.title = L"Размер кадра", .id = L"SettingsVideoSize", .hint = L"Со следующей записи",
                .icon = Icon::Video},
               {L"Не больше 1920 × 1080", L"Исходный размер"},
               [] { return static_cast<int>(app().settings().video.size); },
               [](int index) {
                   app().updateSettings([index](Settings& s) { s.video.size = static_cast<SizeProfile>(index); });
               });
    form.segments({.title = L"Частота кадров", .id = L"SettingsFps"},
                  {{L"30 кадров/с", L"30"}, {L"60 кадров/с", L"60"}},
                  [] { return app().settings().video.fps == 60 ? 1 : 0; },
                  [](int index) {
                      app().updateSettings([index](Settings& s) { s.video.fps = index == 1 ? 60 : 30; });
                  });
    form.segments({.title = L"Качество", .id = L"SettingsQuality"},
                  {{L"Экономное", L"Economy"}, {L"Стандартное", L"Standard"}, {L"Высокое", L"High"}},
                  [] { return static_cast<int>(app().settings().video.quality); },
                  [](int index) {
                      app().updateSettings([index](Settings& s) { s.video.quality = static_cast<Quality>(index); });
                  });
    const TextBlock size = form.note(L"");
    setId(size, L"SettingsSizeEstimate");
    form.watch([size] { size.Text(winrt::hstring{estimate()}); });
    section->buildBorder();

    form.heading(L"Перед стартом");
    form.segments({.title = L"Отсчёт", .id = L"SettingsCountdown", .icon = Icon::Countdown},
                  {{L"Без отсчёта", L"0"}, {L"3 секунды", L"3"}, {L"5 секунд", L"5"}},
                  [] {
                      const int seconds = app().settings().video.countdown;
                      return seconds == 0 ? 0 : seconds == 5 ? 2 : 1;
                  },
                  [](int index) {
                      app().updateSettings(
                          [index](Settings& s) { s.video.countdown = index == 0 ? 0 : index == 2 ? 5 : 3; });
                  });
    form.toggle({.title = L"Проверять перед записью", .id = L"SettingsCheckBeforeStart",
                 .hint = L"Короткая проверка кодировщика и свободного места"},
                [] { return app().settings().video.checkBeforeStart; },
                [](bool on) { app().updateSettings([on](Settings& s) { s.video.checkBeforeStart = on; }); });
    return section;
}

}  // namespace sk::prefs
