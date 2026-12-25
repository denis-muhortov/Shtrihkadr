#include "pch.h"
#include "panel_menus.h"

#include <cmath>
#include <string>
#include <vector>

#include "../controls/ui_kit.h"

namespace sk {
namespace {

using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using winrt::hstring;
using Kind = MenuRow::Kind;

MenuRow action(Command command, const wchar_t* id, std::wstring_view title = {}) {
    const auto info = describe(command, app().state());
    MenuRow row;
    row.icon = info.icon;
    row.title = title.empty() ? info.title : title;
    row.id = id;
    row.keys = ui::hotkeyOf(command);
    row.enabled = app().canExecute(command);
    row.run = [command] { app().execute(command); };
    return row;
}

// Подпись постоянная: состояние показывает отметка, а не смена слов.
MenuRow toggle(Command command, Icon icon, const wchar_t* title, const wchar_t* id, std::function<bool()> checked) {
    MenuRow row;
    row.kind = Kind::Toggle;
    row.icon = icon;
    row.title = title;
    row.id = id;
    row.checked = std::move(checked);
    row.run = [command] { app().execute(command); };
    return row;
}

MenuRow separator() {
    MenuRow row;
    row.kind = Kind::Separator;
    return row;
}

std::vector<MenuRow> shotRows() {
    std::vector<MenuRow> rows{action(Command::ShotRegion, L"ShotRegion"), action(Command::ShotWindow, L"ShotWindow"),
                              action(Command::ShotMonitor, L"ShotMonitor"),
                              action(Command::ShotLastRegion, L"ShotLastRegion"),
                              action(Command::ShotCurrent, L"ShotCurrent")};
    // Выбранный источник мог стать недоступен: пункт текущего кадра называет причину.
    MenuRow& current = rows.back();
    const std::wstring blocker = app().state().source ? app().currentShotBlocker() : std::wstring{};
    if (!blocker.empty()) {
        current.title += L" — " + blocker;
        current.enabled = false;
    }
    return rows;
}

MenuRow pointerRows() {
    const auto flag = [](bool PointerSettings::*field) {
        return [field] { return app().settings().pointer.*field; };
    };
    MenuRow group;
    group.kind = Kind::Group;
    group.icon = Icon::Cursor;
    group.title = L"Курсор и нажатия";
    group.id = L"MorePointer";
    group.rows = {toggle(Command::ToggleCursor, Icon::Cursor, L"Курсор", L"PointerCursor", flag(&PointerSettings::showCursor)),
                  toggle(Command::ToggleHalo, Icon::Halo, L"Подсветка курсора", L"PointerHalo", flag(&PointerSettings::halo)),
                  toggle(Command::ToggleClicks, Icon::Click, L"Клики мыши", L"PointerClicks", flag(&PointerSettings::clicks)),
                  toggle(Command::ToggleShortcuts, Icon::Keyboard, L"Сочетания клавиш", L"PointerShortcuts",
                         flag(&PointerSettings::shortcuts))};
    return group;
}

MenuRow volumeRow(AudioFlow flow) {
    const bool input = flow == AudioFlow::Input;
    const float gain = input ? app().settings().audio.inputGain : app().settings().audio.outputGain;
    const auto percent = [](double value) { return std::to_wstring(std::lround(value)) + L" %"; };

    Slider slider;
    slider.Minimum(0);
    slider.Maximum(200);
    slider.StepFrequency(5);
    slider.Value(std::lround(gain * 100));
    Automation::AutomationProperties::SetName(slider, L"Громкость в записи, проценты");
    Automation::AutomationProperties::SetAutomationId(slider, input ? L"MicrophoneGain" : L"SpeakerGain");
    // Свою подсказку бегунок открывал бы новым окном (см. ui_menu.cpp), поэтому число стоит рядом с названием.
    slider.IsThumbToolTipEnabled(false);
    const auto number = ui::text(percent(slider.Value()), L"SkTextStrong");
    number.HorizontalAlignment(HorizontalAlignment::Right);
    slider.ValueChanged([flow, number, percent](auto&&, Primitives::RangeBaseValueChangedEventArgs const& args) {
        number.Text(hstring{percent(args.NewValue())});
        app().setGain(flow, static_cast<float>(args.NewValue() / 100));
    });

    Grid title;
    title.Children().Append(ui::iconLabel(Icon::Volume, L"Громкость в записи", 18));
    title.Children().Append(number);
    StackPanel content;
    content.Margin({10, 6, 10, 0});
    content.Children().Append(title);
    content.Children().Append(slider);
    MenuRow row;
    row.kind = Kind::Element;
    row.element = content;
    return row;
}

std::vector<MenuRow> deviceRows(AudioFlow flow, const std::vector<AudioDevice>& devices) {
    const bool input = flow == AudioFlow::Input;
    const Icon icon = input ? Icon::Microphone : Icon::Speaker;
    std::vector<MenuRow> rows;
    const auto device = [&](std::wstring title, const std::string& id) {
        MenuRow row;
        row.kind = Kind::Choice;
        row.icon = icon;
        row.title = std::move(title);
        row.id = id.empty() ? L"DeviceDefault" : L"Device";
        row.checked = [id, input] {
            const auto& audio = app().settings().audio;
            return id == (input ? audio.inputDevice : audio.outputDevice);
        };
        row.run = [id, input] {
            if (input) app().selectInputDevice(id);
            else app().selectOutputDevice(id);
        };
        rows.push_back(std::move(row));
    };
    device(L"Как в Windows", {});
    for (const auto& one : devices) device(one.name, one.id);
    if (devices.empty()) {
        MenuRow none;
        none.icon = input ? Icon::MicrophoneOff : Icon::SpeakerOff;
        none.title = input ? L"Микрофон не найден" : L"Устройство вывода не найдено";
        none.enabled = false;
        rows.push_back(std::move(none));
    }
    rows.push_back(separator());
    rows.push_back(volumeRow(flow));
    rows.push_back(action(Command::OpenAudioSettings, L"DeviceLevel", L"Проверить уровень"));
    return rows;
}

}  // namespace

MenuWindow& PanelMenus::window() {
    if (!window_) window_ = std::make_unique<MenuWindow>();
    return *window_;
}

void PanelMenus::close() {
    ++devicesAsked_;
    if (window_) window_->close();
}

void PanelMenus::showCamera(Anchor const& anchor, HWND owner) {
    ++devicesAsked_;
    window().open(PanelPopup::Camera, L"Снимок", shotRows(), anchor, owner);
}

void PanelMenus::showAudio(Anchor const& anchor, HWND owner, AudioFlow flow) {
    const unsigned mine = ++devicesAsked_;
    const auto devices = std::make_shared<std::vector<AudioDevice>>();
    app().background([devices, flow] { *devices = audioDevices(flow); },
                     life_.wrap([this, devices, flow, owner, mine, weak = winrt::make_weak(anchor)] {
                         const auto target = weak.get();
                         if (!target || mine != devicesAsked_ || !target.XamlRoot() || !IsWindowVisible(owner)) return;
                         const bool input = flow == AudioFlow::Input;
                         window().open(input ? PanelPopup::Microphone : PanelPopup::Speaker,
                                       input ? L"Микрофон" : L"Звук компьютера", deviceRows(flow, *devices), target, owner);
                     }));
}

void PanelMenus::showMore(Anchor const& anchor, HWND owner, int overflow) {
    ++devicesAsked_;
    const AppState& state = app().state();
    const bool ready = state.mode == PanelMode::Ready;
    std::vector<MenuRow> rows;

    // Состояние записи и то, что не поместилось на панели.
    if (!ready && overflow >= 1) rows.push_back(action(Command::ToggleDrawing, L"MoreDraw", L"Рисовать"));
    if (ready || overflow >= 1) rows.push_back(action(Command::EditMasks, L"MoreMasks", L"Скрыть участок"));
    if (state.maskCount > 0) rows.push_back(action(Command::RemoveMasks, L"MoreRemoveMasks", L"Снять маски"));
    // Для перекрытого окна предпросмотр нужен и без остановки записи.
    const bool session = state.mode == PanelMode::Recording || state.mode == PanelMode::Paused ||
                         state.mode == PanelMode::Attention;
    if (session) rows.push_back(action(Command::CheckFrame, L"MoreCheckFrame"));
    if (overflow >= 2) {
        MenuRow shots;
        shots.kind = Kind::Group;
        shots.icon = Icon::Screenshot;
        shots.title = L"Снимок";
        shots.id = L"MoreShots";
        shots.rows = shotRows();
        rows.push_back(std::move(shots));
    }
    rows.push_back(pointerRows());
    rows.push_back(toggle(Command::ToggleFrame, Icon::Region, L"Рамка вокруг записи", L"MoreFrame",
                          [] { return app().settings().general.sourceFrame; }));
    rows.push_back(toggle(Command::TogglePin, Icon::Pin, L"Панель поверх окон", L"MorePin",
                          [] { return app().state().pinned; }));
    rows.push_back(separator());
    rows.push_back(action(Command::OpenHistory, L"MoreHistory"));
    rows.push_back(action(Command::OpenVideoFolder, L"MoreVideoFolder"));
    rows.push_back(action(Command::OpenShotFolder, L"MoreShotFolder"));
    rows.push_back(separator());
    rows.push_back(action(Command::OpenSettings, L"MoreSettings"));
    rows.push_back(action(Command::OpenHelp, L"MoreHelp"));
    rows.push_back(action(Command::HidePanel, L"MoreHide"));
    rows.push_back(action(Command::Exit, L"MoreExit"));
    window().open(PanelPopup::More, L"Дополнительные действия", rows, anchor, owner);
}

}  // namespace sk
