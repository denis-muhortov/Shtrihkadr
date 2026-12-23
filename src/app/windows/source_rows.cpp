#include "pch.h"
#include "source_rows.h"

namespace sk::picker {
namespace {

using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using winrt::hstring;

void column(Grid const& grid, FrameworkElement const& child, GridLength width) {
    ColumnDefinition definition;
    definition.Width(width);
    grid.ColumnDefinitions().Append(definition);
    Grid::SetColumn(child, static_cast<int32_t>(grid.ColumnDefinitions().Size() - 1));
    grid.Children().Append(child);
}

TextBlock line(std::wstring_view value, std::wstring_view style) {
    auto block = ui::text(value, style);
    block.TextWrapping(TextWrapping::NoWrap);
    block.TextTrimming(TextTrimming::CharacterEllipsis);
    return block;
}

}  // namespace

SourceRow makeRow(const RowSpec& spec, FrameworkElement const& theme) {
    SourceRow row;
    row.target = spec.target;
    row.search = spec.search;
    row.thumbnail = spec.thumbnail;
    row.name = spec.title + (spec.details.empty() ? L"" : L", " + spec.details);

    const auto pixels = GridLengthHelper::Auto();
    Grid grid;
    grid.ColumnSpacing(12);

    if (!spec.badge.empty()) {
        row.badge = Border();
        row.badge.Width(32);
        row.badge.Height(24);
        row.badge.CornerRadius({6, 6, 6, 6});
        row.badge.VerticalAlignment(VerticalAlignment::Center);
        auto number = line(spec.badge, L"SkTextStrong");
        number.HorizontalAlignment(HorizontalAlignment::Center);
        number.VerticalAlignment(VerticalAlignment::Center);
        row.badge.Child(number);
        column(grid, row.badge, pixels);
    }

    Grid preview;
    preview.Width(64);
    preview.Height(40);
    preview.CornerRadius({6, 6, 6, 6});
    preview.Background(ui::brush(theme, L"SkChipBrush"));
    row.placeholder = makeIcon(spec.icon, 20);
    row.placeholder.HorizontalAlignment(HorizontalAlignment::Center);
    row.placeholder.VerticalAlignment(VerticalAlignment::Center);
    preview.Children().Append(row.placeholder);
    row.picture = Controls::Image();
    row.picture.Stretch(Media::Stretch::Uniform);
    preview.Children().Append(row.picture);
    column(grid, preview, pixels);

    StackPanel labels;
    labels.VerticalAlignment(VerticalAlignment::Center);
    labels.Children().Append(line(spec.title, L"SkTextStrong"));
    if (!spec.details.empty()) labels.Children().Append(line(spec.details, L"SkCaption"));
    column(grid, labels, GridLengthHelper::FromValueAndType(1, GridUnitType::Star));

    row.check = makeIcon(Icon::Check, 20);
    row.check.VerticalAlignment(VerticalAlignment::Center);
    row.check.Foreground(ui::brush(theme, L"SkAccentBrush"));
    row.check.Visibility(Visibility::Collapsed);
    column(grid, row.check, pixels);

    row.button = Button();
    row.button.Style(ui::style(L"SkIconButton"));
    row.button.HorizontalAlignment(HorizontalAlignment::Stretch);
    row.button.HorizontalContentAlignment(HorizontalAlignment::Stretch);
    row.button.MinHeight(52);
    row.button.Padding({8, 6, 8, 6});
    row.button.Content(grid);
    row.button.IsEnabled(spec.enabled);
    Automation::AutomationProperties::SetAutomationId(row.button, hstring{spec.id});
    ToolTipService::SetToolTip(row.button, winrt::box_value(hstring{row.name}));
    markRow(row, false, theme);
    return row;
}

void markRow(const SourceRow& row, bool selected, FrameworkElement const& theme) {
    row.check.Visibility(selected ? Visibility::Visible : Visibility::Collapsed);
    if (selected) row.button.Background(ui::brush(theme, L"SkRowSelectedBrush"));
    else row.button.ClearValue(Control::BackgroundProperty());
    if (row.badge) {
        row.badge.Background(ui::brush(theme, selected ? L"SkAccentBrush" : L"SkChipBrush"));
        row.badge.Child().as<TextBlock>().Foreground(ui::brush(theme, selected ? L"SkAccentForeBrush" : L"SkTextBrush"));
    }
    const std::wstring name = selected ? row.name + L", выбрано" : row.name;
    Automation::AutomationProperties::SetName(row.button, hstring{name});
}

}  // namespace sk::picker
