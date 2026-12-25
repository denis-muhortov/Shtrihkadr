#include "pch.h"
#include "settings_sections.h"

#include <algorithm>

#include "settings_colors.h"
#include "settings_ink.h"
#include "settings_preview.h"

namespace sk::prefs {
namespace {

using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;

void setShortcut(const std::string& id, bool on) {
    app().updateSettings([&id, on](Settings& s) {
        auto& list = s.pointer.allowedShortcuts;
        std::erase(list, id);
        if (on) list.push_back(id);
    });
}

// Флажки разрешённых команд в четыре столбца.
void buildShortcutList(Form& form) {
    constexpr int kColumns = 4;
    Grid grid;
    for (int i = 0; i < kColumns; ++i) {
        ColumnDefinition part;
        part.Width({1, GridUnitType::Star});
        grid.ColumnDefinitions().Append(part);
    }
    Automation::AutomationProperties::SetName(grid, L"Разрешённые сочетания");
    int cell = 0;
    for (const ShortcutHint& hint : knownShortcutHints()) {
        if (cell % kColumns == 0) {
            RowDefinition automatic;
            automatic.Height({0, GridUnitType::Auto});
            grid.RowDefinitions().Append(automatic);
        }
        CheckBox box;
        box.MinWidth(0);
        box.MinHeight(36);
        box.Padding({8, 7, 0, 0});  // подпись вровень с квадратом: стандартный отступ рассчитан на другой шрифт
        TextBlock caption;  // при крупном тексте переносится, а не обрезается
        caption.TextWrapping(TextWrapping::Wrap);
        caption.Text(winrt::hstring{hint.label});
        box.Content(caption);
        Automation::AutomationProperties::SetName(box, winrt::hstring{hint.label});
        const std::wstring id = L"SettingsShortcut" + std::wstring(hint.label);
        setId(box, id);
        Grid::SetRow(box, cell / kColumns);
        Grid::SetColumn(box, cell % kColumns);
        grid.Children().Append(box);
        box.Click([key = hint.id](auto&& sender, auto&&) {
            const auto checked = sender.template as<CheckBox>().IsChecked();
            setShortcut(key, checked && checked.Value());
        });
        form.watch([box, key = hint.id] {
            const auto& list = app().settings().pointer.allowedShortcuts;
            box.IsChecked(std::find(list.begin(), list.end(), key) != list.end());
        });
        ++cell;
    }
    form.add(grid);
}

class LookSection final : public Section, public std::enable_shared_from_this<LookSection> {
public:
    explicit LookSection(StackPanel host) : form_(std::move(host)) {}

    void build() {
        buildPointer();
        form_.heading(L"Сочетания клавиш в ролике");
        form_.toggle({.title = L"Показывать сочетания", .id = L"SettingsShortcuts",
                      .hint = L"Обычный набор текста не показывается"},
                     [] { return app().settings().pointer.shortcuts; },
                     [](bool on) { app().updateSettings([on](Settings& s) { s.pointer.shortcuts = on; }); });
        buildShortcutList(form_);
        watchShown(form_.last(), [] { return app().settings().pointer.shortcuts; });
        preview_->build(form_);
        buildInkSettings(form_);
        preview_->sync();
    }

    void changed(AppChange) override {
        form_.refresh();
        preview_->sync();
    }
    void shown() override { changed(AppChange::Theme); }

private:
    // Строка видна, только пока включено то, что она настраивает.
    void watchShown(UIElement const& row, bool (*shown)()) {
        form_.watch([row, shown] { reveal(row, shown()); });
    }

    void buildPointer() {
        const auto halo = [] { return app().settings().pointer.halo; };
        form_.heading(L"Указатель");
        form_.toggle({.title = L"Показывать курсор", .id = L"SettingsCursor"},
                     [] { return app().settings().pointer.showCursor; },
                     [](bool on) { app().updateSettings([on](Settings& s) { s.pointer.showCursor = on; }); });
        form_.toggle({.title = L"Подсветить курсор", .id = L"SettingsHalo"},
                     [] { return app().settings().pointer.halo; },
                     [](bool on) { app().updateSettings([on](Settings& s) { s.pointer.halo = on; }); });
        form_.slider({.title = L"Размер подсветки", .id = L"SettingsHaloSize"}, {24, 120, 4},
                     [] { return static_cast<double>(app().settings().pointer.haloSize); },
                     [](double value) {
                         app().updateSettings(
                             [value](Settings& s) { s.pointer.haloSize = static_cast<int>(value); });
                     });
        watchShown(form_.last(), halo);
        colorPicker(form_, {.title = L"Цвет подсветки", .id = L"SettingsHaloColor"},
                    [] { return app().settings().pointer.haloColor; },
                    [](std::uint32_t color) {
                        app().updateSettings([color](Settings& s) { s.pointer.haloColor = color; });
                    });
        watchShown(form_.last(), halo);
        form_.slider({.title = L"Непрозрачность подсветки", .id = L"SettingsHaloOpacity"}, {10, 90, 5, L"%"},
                     [] { return static_cast<double>(app().settings().pointer.haloOpacity); },
                     [](double value) {
                         app().updateSettings(
                             [value](Settings& s) { s.pointer.haloOpacity = static_cast<int>(value); });
                     });
        watchShown(form_.last(), halo);
        form_.toggle({.title = L"Показывать клики мыши", .id = L"SettingsClicks"},
                     [] { return app().settings().pointer.clicks; },
                     [](bool on) { app().updateSettings([on](Settings& s) { s.pointer.clicks = on; }); });
    }

    Form form_;
    std::shared_ptr<PointerPreview> preview_ = std::make_shared<PointerPreview>();
};

}  // namespace

std::shared_ptr<Section> makeLookSection(const SectionContext& context) {
    auto section = std::make_shared<LookSection>(context.host);
    section->build();
    return section;
}

}  // namespace sk::prefs
