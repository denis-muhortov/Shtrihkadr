#include "pch.h"
#include "HelpWindow.xaml.h"
#if __has_include("HelpWindow.g.cpp")
#include "HelpWindow.g.cpp"
#endif

#include <string>

#include "../controls/ui_kit.h"
#include "../model/app_controller.h"
#include "help_common.h"

namespace winrt::Shtrihkadr::implementation {

using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;

void HelpWindow::init() {
    Version().Text(hstring{L"Версия " + sk::help::versionText()});
    sk::ui::setTip(EditKeys(), L"Открыть настройки клавиш", true);
    sk::ui::setTip(Diagnostics(), L"Открыть отчёт в настройках", true);
    EditKeys().Click([](auto&&, auto&&) { sk::app().execute(sk::Command::OpenHotkeySettings); });
    Diagnostics().Click([](auto&&, auto&&) {
        sk::app().windows().showSettings(static_cast<int>(sk::SettingsSection::Data));
    });
    showKeys();
}

void HelpWindow::showKeys() {
    Keys().Children().Clear();
    Keys().RowDefinitions().Clear();
    for (std::size_t i = 0; i < sk::kHotkeyCount; ++i) {
        const auto command = static_cast<sk::HotkeyCommand>(i);
        const sk::Hotkey& key = sk::app().settings().hotkeys[i];
        std::wstring shown = !key.enabled || key.empty() ? std::wstring(L"Отключено") : sk::hotkeyText(key);
        if (key.enabled && sk::app().hotkeyBusy(command)) shown += L" · занято";

        RowDefinition automatic;
        automatic.Height({0, GridUnitType::Auto});
        Keys().RowDefinitions().Append(automatic);
        const auto name = sk::ui::text(sk::hotkeyTitle(command));
        const auto keys = sk::ui::text(shown, L"SkTextStrong");
        Grid::SetRow(name, static_cast<int>(i));
        Grid::SetRow(keys, static_cast<int>(i));
        Grid::SetColumn(keys, 1);
        Keys().Children().Append(name);
        Keys().Children().Append(keys);
    }
}

void HelpWindow::paintBrand() {
    sk::help::showBrand(Logo(), sk::help::themedBrand(L"logo-light.svg", L"logo-dark.svg", L"logo-mono.svg"), Root());
    sk::help::showBrand(Mark(), sk::help::themedBrand(L"mark.svg", L"mark.svg", L"mark-mono.svg"), Root());
}

}  // namespace winrt::Shtrihkadr::implementation
