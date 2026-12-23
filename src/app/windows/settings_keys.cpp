#include "pch.h"
#include "settings_sections.h"

#include <array>

#include "../../core/base/text.h"

namespace sk::prefs {
namespace {

using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;

constexpr wchar_t kChange[] = L"Изменить";
constexpr wchar_t kPress[] = L"Нажмите клавиши…";

bool isModifier(std::uint32_t key) {
    return key == VK_SHIFT || key == VK_CONTROL || key == VK_MENU || key == VK_LWIN || key == VK_RWIN ||
           (key >= VK_LSHIFT && key <= VK_RMENU);
}

std::uint32_t pressedModifiers() {
    std::uint32_t modifiers = 0;
    if (GetKeyState(VK_CONTROL) < 0) modifiers |= Hotkey::kCtrl;
    if (GetKeyState(VK_MENU) < 0) modifiers |= Hotkey::kAlt;
    if (GetKeyState(VK_SHIFT) < 0) modifiers |= Hotkey::kShift;
    if (GetKeyState(VK_LWIN) < 0 || GetKeyState(VK_RWIN) < 0) modifiers |= Hotkey::kWin;
    return modifiers;
}

std::wstring duplicateText(const HotkeyMap& map, std::size_t self, const Hotkey& candidate) {
    for (std::size_t i = 0; i < kHotkeyCount; ++i) {
        if (i != self && map[i].enabled && map[i].key == candidate.key && map[i].modifiers == candidate.modifiers)
            return L"Уже используется: " + hotkeyTitle(static_cast<HotkeyCommand>(i)) + L".";
    }
    return L"Сочетание уже используется.";
}

// Пока идёт ввод, глобальные сочетания сняты; любой выход из ввода обязан вернуть их.
class KeysSection final : public Section, public std::enable_shared_from_this<KeysSection> {
public:
    explicit KeysSection(StackPanel host) : form_(std::move(host)) {}

    void build() {
        form_.note(L"Нажмите «Изменить» и новое сочетание с Ctrl, Alt или Win. Esc отменяет ввод.");
        for (std::size_t i = 0; i < kHotkeyCount; ++i) buildLine(i);
        auto reset = action(Icon::Restore, L"Сбросить", L"SettingsHotkeysReset", [weak = weak_from_this()] {
            const auto self = weak.lock();
            if (!self) return;
            self->cancel();
            for (auto& line : self->lines_) line.status.show(L"");
            app().resetHotkeys();
        });
        ui::describeElement(reset, L"Сбросить все сочетания");
        reset.HorizontalAlignment(HorizontalAlignment::Left);
        reset.Margin({0, 12, 0, 0});
        form_.add(reset);
        sync();
    }

    void changed(AppChange) override { sync(); }
    void shown() override { sync(); }
    void hidden() override { cancel(); }
    void deactivated() override { cancel(); }

private:
    struct Line {
        TextBlock keys{nullptr};
        Button change{nullptr};
        ToggleSwitch enabled{nullptr};
        Warning status;
    };

    void buildLine(std::size_t index) {
        Line& entry = lines_[index];
        const auto command = static_cast<HotkeyCommand>(index);
        const std::wstring title = hotkeyTitle(command);
        const std::wstring prefix = L"SettingsHotkey" + toWide(hotkeyId(command));

        Grid grid;
        grid.ColumnSpacing(12);
        grid.Padding({0, 6, 0, 6});
        for (const double width : {0.0, 150.0, 150.0, 0.0}) {
            ColumnDefinition part;
            if (width > 0) part.Width({width, GridUnitType::Pixel});
            else part.Width({1, grid.ColumnDefinitions().Size() == 0 ? GridUnitType::Star : GridUnitType::Auto});
            grid.ColumnDefinitions().Append(part);
        }
        auto name = ui::text(title);
        name.VerticalAlignment(VerticalAlignment::Center);
        entry.keys = ui::text(L"", L"SkTextStrong");
        entry.keys.VerticalAlignment(VerticalAlignment::Center);
        setId(entry.keys, prefix + L"Keys");

        entry.change = Button();
        entry.change.Style(ui::style(L"SkTextButton"));
        entry.change.HorizontalAlignment(HorizontalAlignment::Stretch);
        entry.change.Content(winrt::box_value(winrt::hstring{kChange}));
        ui::describeElement(entry.change, L"Изменить сочетание: " + title);
        setId(entry.change, prefix + L"Change");

        entry.enabled = ToggleSwitch();
        entry.enabled.MinWidth(0);
        entry.enabled.MinHeight(36);
        entry.enabled.OnContent(winrt::box_value(L"Вкл."));
        entry.enabled.OffContent(winrt::box_value(L"Выкл."));
        Automation::AutomationProperties::SetName(entry.enabled, winrt::hstring{L"Использовать сочетание: " + title});
        setId(entry.enabled, prefix + L"Enabled");

        Grid::SetColumn(entry.keys, 1);
        Grid::SetColumn(entry.change, 2);
        Grid::SetColumn(entry.enabled, 3);
        grid.Children().Append(name);
        grid.Children().Append(entry.keys);
        grid.Children().Append(entry.change);
        grid.Children().Append(entry.enabled);
        form_.add(grid);
        entry.status = form_.warning();

        const auto weak = weak_from_this();
        entry.change.Click([weak, index](auto&&, auto&&) {
            const auto self = weak.lock();
            if (!self) return;
            if (self->capturing_ == static_cast<int>(index)) self->cancel();
            else self->begin(index);
        });
        entry.change.PreviewKeyDown([weak, index](auto&&, Input::KeyRoutedEventArgs const& e) {
            if (const auto self = weak.lock()) self->press(index, e);
        });
        entry.change.LostFocus([weak, index](auto&&, auto&&) {
            const auto self = weak.lock();
            if (self && self->capturing_ == static_cast<int>(index)) self->cancel();
        });
        entry.enabled.Toggled([weak, index](auto&&, auto&&) {
            const auto self = weak.lock();
            if (self && !Form::refreshing()) self->toggle(index);
        });
    }

    void begin(std::size_t index) {
        cancel();
        app().suspendHotkeys(true);
        capturing_ = static_cast<int>(index);
        Line& entry = lines_[index];
        entry.status.show(L"");
        entry.change.Content(winrt::box_value(winrt::hstring{kPress}));
        entry.change.Focus(FocusState::Keyboard);
        ui::announce(entry.change, L"Нажмите новое сочетание. Esc отменяет ввод.");
    }

    void cancel() {
        if (capturing_ < 0) return;
        Line& entry = lines_[static_cast<std::size_t>(capturing_)];
        capturing_ = -1;
        entry.change.Content(winrt::box_value(winrt::hstring{kChange}));
        entry.status.show(L"");
        app().suspendHotkeys(false);
    }

    void press(std::size_t index, Input::KeyRoutedEventArgs const& e) {
        if (capturing_ != static_cast<int>(index)) return;
        const auto key = static_cast<std::uint32_t>(e.Key());
        const std::uint32_t modifiers = pressedModifiers();
        // Tab без модификаторов уводит фокус, уход фокуса отменяет ввод.
        if (key == VK_TAB && (modifiers & ~Hotkey::kShift) == 0) return;
        e.Handled(true);
        if (e.KeyStatus().WasKeyDown || isModifier(key)) return;
        if (key == VK_ESCAPE && modifiers == 0) {
            cancel();
            return;
        }
        const Hotkey candidate{modifiers, key, true};
        const HotkeyMap& map = app().settings().hotkeys;
        switch (checkHotkey(map, static_cast<HotkeyCommand>(index), candidate)) {
        case HotkeyIssue::None: break;
        case HotkeyIssue::NeedsModifier: lines_[index].status.show(L"Добавьте Ctrl, Alt или Win."); return;
        case HotkeyIssue::Reserved: lines_[index].status.show(L"Это сочетание занято Windows или не подходит."); return;
        case HotkeyIssue::Duplicate: lines_[index].status.show(duplicateText(map, index, candidate)); return;
        }
        // Сначала запомнить, потом вернуть регистрацию: так проверяется уже новое сочетание.
        app().updateSettings([index, candidate](Settings& s) { s.hotkeys[index] = candidate; });
        cancel();
    }

    void toggle(std::size_t index) {
        const bool on = lines_[index].enabled.IsOn();
        Hotkey next = app().settings().hotkeys[index];
        if (next.enabled == on) return;
        next.enabled = on;
        const HotkeyMap& map = app().settings().hotkeys;
        if (on && checkHotkey(map, static_cast<HotkeyCommand>(index), next) == HotkeyIssue::Duplicate) {
            const std::wstring reason = duplicateText(map, index, next);
            sync();
            lines_[index].status.show(reason);
            return;
        }
        app().updateSettings([index, next](Settings& s) { s.hotkeys[index] = next; });
    }

    void sync() {
        Form::quietly([this] {
            for (std::size_t i = 0; i < kHotkeyCount; ++i) {
                Line& entry = lines_[i];
                if (!entry.keys) continue;
                const Hotkey& key = app().settings().hotkeys[i];
                entry.keys.Text(winrt::hstring{hotkeyText(key)});
                entry.enabled.IsOn(key.enabled);
                if (capturing_ >= 0) continue;  // пока ввод открыт, регистрация снята
                const bool busy = key.enabled && app().hotkeyBusy(static_cast<HotkeyCommand>(i));
                entry.status.show(busy ? L"Сочетание занято" : L"");
            }
        });
    }

    Form form_;
    std::array<Line, kHotkeyCount> lines_;
    int capturing_ = -1;
};

}  // namespace

std::shared_ptr<Section> makeKeysSection(const SectionContext& context) {
    auto section = std::make_shared<KeysSection>(context.host);
    section->build();
    return section;
}

}  // namespace sk::prefs
