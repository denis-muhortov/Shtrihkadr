#include "pch.h"
#include "panel_menus.h"

#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include "../controls/ui_kit.h"

namespace sk::panel {
namespace {

using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using winrt::hstring;

void open(MenuFlyout const& menu, FrameworkElement const& anchor, HWND owner) {
    SetForegroundWindow(owner);
    menu.Placement(Primitives::FlyoutPlacementMode::BottomEdgeAlignedLeft);
    menu.ShowAt(anchor);
}

template <class Item>
void add(MenuFlyout const& menu, Item const& item, std::wstring_view id) {
    Automation::AutomationProperties::SetAutomationId(item, hstring{id});
    menu.Items().Append(item);
}

MenuFlyoutItem commandItem(Command command, std::wstring_view title) {
    const auto info = describe(command, app().state());
    auto item = ui::menuItem(info.icon, title, [command] { app().execute(command); }, app().canExecute(command));
    if (const auto keys = ui::hotkeyOf(command); !keys.empty()) item.KeyboardAcceleratorTextOverride(hstring{keys});
    return item;
}

template <class Items>
void appendShotModes(Items const& items) {
    const std::pair<Command, const wchar_t*> modes[] = {
        {Command::ShotCurrent, L"ShotCurrent"}, {Command::ShotMonitor, L"ShotMonitor"},
        {Command::ShotWindow, L"ShotWindow"},   {Command::ShotLastRegion, L"ShotLastRegion"},
        {Command::ShotRegion, L"ShotRegion"}};
    // Выбранный источник мог стать недоступен: пункт текущего кадра называет причину.
    const std::wstring blocker = app().state().source ? app().currentShotBlocker() : std::wstring{};
    for (const auto& [command, id] : modes) {
        const auto item = ui::menuItem(command);
        if (command == Command::ShotCurrent && !blocker.empty()) {
            item.Text(item.Text() + L" — " + hstring{blocker});
            item.IsEnabled(false);
        }
        Automation::AutomationProperties::SetAutomationId(item, id);
        items.Append(item);
    }
}

MenuFlyoutSubItem pointerMenu(const std::vector<MenuFlyoutSubItem>& nested) {
    auto menu = ui::nestedMenu(nested, Icon::Cursor, L"Курсор и нажатия", L"MorePointer");
    const PointerSettings& pointer = app().settings().pointer;
    const auto toggle = [&menu](Command command, Icon icon, const wchar_t* title, bool on, const wchar_t* id) {
        const auto item = ui::menuToggle(icon, title, on, [command] { app().execute(command); });
        Automation::AutomationProperties::SetAutomationId(item, id);
        menu.Items().Append(item);
    };
    toggle(Command::ToggleCursor, Icon::Cursor, L"Показывать курсор", pointer.showCursor, L"PointerCursor");
    toggle(Command::ToggleHalo, Icon::Halo, L"Подсветка курсора", pointer.halo, L"PointerHalo");
    toggle(Command::ToggleClicks, Icon::Click, L"Показывать клики мыши", pointer.clicks, L"PointerClicks");
    toggle(Command::ToggleShortcuts, Icon::Keyboard, L"Показывать сочетания клавиш", pointer.shortcuts, L"PointerShortcuts");
    return menu;
}

void showVolume(FrameworkElement const& anchor, AudioFlow flow) {
    const bool input = flow == AudioFlow::Input;
    const float gain = input ? app().settings().audio.inputGain : app().settings().audio.outputGain;
    const std::wstring title = input ? L"Громкость микрофона в записи" : L"Громкость звука компьютера в записи";

    Slider slider;
    slider.Minimum(0);
    slider.Maximum(200);
    slider.StepFrequency(5);
    slider.Value(std::lround(gain * 100));
    Automation::AutomationProperties::SetName(slider, hstring{title + L", проценты"});
    Automation::AutomationProperties::SetAutomationId(slider, input ? L"MicrophoneGain" : L"SpeakerGain");
    // Свою подсказку бегунок открывал бы новым окном (см. ui_menu.cpp), поэтому число стоит рядом с названием.
    slider.IsThumbToolTipEnabled(false);
    const auto percent = [](double value) { return std::to_wstring(std::lround(value)) + L" %"; };
    const auto number = ui::text(percent(slider.Value()), L"SkTextStrong");
    slider.ValueChanged([flow, number, percent](auto&&, Primitives::RangeBaseValueChangedEventArgs const& args) {
        number.Text(hstring{percent(args.NewValue())});
        app().setGain(flow, static_cast<float>(args.NewValue() / 100));
    });

    StackPanel content;
    content.Width(240);
    content.Spacing(4);
    content.Children().Append(ui::text(title, L"SkText"));
    content.Children().Append(number);
    content.Children().Append(slider);
    content.Children().Append(ui::text(L"Меняет только файл. 100 % — без изменения.", L"SkCaption"));

    ui::applyTouch(content);
    ui::makeFlyout(anchor, L"Volume", content).ShowAt(anchor);
}

void showDevices(FrameworkElement const& anchor, HWND owner, AudioFlow flow, const std::vector<AudioDevice>& devices) {
    const bool input = flow == AudioFlow::Input;
    const std::string current = input ? app().settings().audio.inputDevice : app().settings().audio.outputDevice;
    auto menu = ui::makeMenu(anchor, input ? L"Microphone" : L"Speaker");

    const auto device = [&](std::wstring_view title, const std::string& id) {
        RadioMenuFlyoutItem item;
        item.Text(hstring{title});
        item.GroupName(L"SkAudioDevice");
        item.IsChecked(id == current);
        item.Click([id, input](auto&&, auto&&) {
            if (input) app().selectInputDevice(id);
            else app().selectOutputDevice(id);
        });
        Automation::AutomationProperties::SetAutomationId(item, id.empty() ? L"DeviceDefault" : L"Device");
        menu.Items().Append(item);
    };
    device(L"По умолчанию в Windows", {});
    for (const auto& one : devices) device(one.name, one.id);
    if (devices.empty()) {
        const auto none = ui::menuItem(input ? Icon::MicrophoneOff : Icon::SpeakerOff,
                                       input ? L"Микрофон не найден" : L"Устройство вывода не найдено", {}, false);
        menu.Items().Append(none);
    }
    menu.Items().Append(ui::menuSeparator());

    const float gain = input ? app().settings().audio.inputGain : app().settings().audio.outputGain;
    const std::wstring volume = L"Громкость в записи · " + std::to_wstring(std::lround(gain * 100)) + L" %";
    add(menu, ui::menuItem(Icon::Volume, volume, [weak = winrt::make_weak(anchor), flow] {
            // Ползунок открывается после закрытия меню, иначе оно закроет и его.
            app().post([weak, flow] {
                if (const auto target = weak.get(); target && target.XamlRoot()) showVolume(target, flow);
            });
        }), L"DeviceVolume");
    add(menu, ui::menuItem(Icon::AudioLevel, L"Проверить уровень…",
                           [] { app().execute(Command::OpenAudioSettings); }), L"DeviceLevel");
    open(menu, anchor, owner);
}

}  // namespace

void showCameraMenu(FrameworkElement const& anchor, HWND owner) {
    auto menu = ui::makeMenu(anchor, L"Camera");
    appendShotModes(menu.Items());
    open(menu, anchor, owner);
}

void showAudioMenu(FrameworkElement const& anchor, HWND owner, AudioFlow flow) {
    static unsigned generation = 0;  // только поток интерфейса
    const unsigned mine = ++generation;
    const auto devices = std::make_shared<std::vector<AudioDevice>>();
    app().background([devices, flow] { *devices = audioDevices(flow); },
                     [devices, flow, owner, mine, weak = winrt::make_weak(anchor)] {
                         const auto target = weak.get();
                         if (!target || mine != generation || !target.XamlRoot() || !IsWindowVisible(owner)) return;
                         showDevices(target, owner, flow, *devices);
                     });
}

void showMoreMenu(FrameworkElement const& anchor, HWND owner, int overflow) {
    const AppState& state = app().state();
    const bool ready = state.mode == PanelMode::Ready;
    std::vector<MenuFlyoutSubItem> nested;
    auto menu = ui::makeMenu(anchor, L"More", &nested);

    // Состояние записи и то, что не поместилось на панели.
    if (!ready && overflow >= 1) add(menu, commandItem(Command::ToggleDrawing, L"Рисовать"), L"MoreDraw");
    if (ready || overflow >= 1) add(menu, commandItem(Command::EditMasks, L"Скрыть участок…"), L"MoreMasks");
    if (ready || state.maskCount > 0) add(menu, commandItem(Command::RemoveMasks, L"Снять маски"), L"MoreRemoveMasks");
    // Для перекрытого окна предпросмотр нужен и без остановки записи.
    const bool session = state.mode == PanelMode::Recording || state.mode == PanelMode::Paused ||
                         state.mode == PanelMode::Attention;
    if (session) add(menu, ui::menuItem(Command::CheckFrame), L"MoreCheckFrame");
    const auto shots = ui::nestedMenu(nested, Icon::Screenshot, L"Снимок", L"MoreShots");
    appendShotModes(shots.Items());
    shots.Visibility(overflow >= 2 ? Visibility::Visible : Visibility::Collapsed);
    menu.Items().Append(shots);
    menu.Items().Append(pointerMenu(nested));
    menu.Items().Append(ui::menuSeparator());

    add(menu, ui::menuItem(Command::ToggleCompact), L"MoreCompact");
    add(menu, ui::menuItem(Command::TogglePin), L"MorePin");
    menu.Items().Append(ui::menuSeparator());
    add(menu, ui::menuItem(Command::OpenHistory), L"MoreHistory");
    add(menu, ui::menuItem(Command::OpenVideoFolder), L"MoreVideoFolder");
    add(menu, ui::menuItem(Command::OpenShotFolder), L"MoreShotFolder");
    menu.Items().Append(ui::menuSeparator());
    add(menu, ui::menuItem(Command::OpenSettings), L"MoreSettings");
    add(menu, ui::menuItem(Command::OpenHelp), L"MoreHelp");
    menu.Items().Append(ui::menuSeparator());
    add(menu, ui::menuItem(Command::HidePanel), L"MoreHide");
    add(menu, ui::menuItem(Command::Exit), L"MoreExit");
    open(menu, anchor, owner);
}

}  // namespace sk::panel
