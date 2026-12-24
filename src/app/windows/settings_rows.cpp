#include "pch.h"
#include "settings_rows.h"

#include <cmath>

namespace sk::prefs {
namespace {

using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using winrt::box_value;
using winrt::hstring;

int quietDepth = 0;  // только поток интерфейса

void name(DependencyObject const& element, std::wstring_view title) {
    Automation::AutomationProperties::SetName(element, hstring{title});
}

}  // namespace

void setId(DependencyObject const& element, std::wstring_view id) {
    Automation::AutomationProperties::SetAutomationId(element, hstring{id});
}

void setVisible(UIElement const& element, bool visible) {
    element.Visibility(visible ? Visibility::Visible : Visibility::Collapsed);
}

StackPanel column(double spacing) {
    StackPanel panel;
    panel.Spacing(spacing);
    return panel;
}

StackPanel line(double spacing) {
    StackPanel panel;
    panel.Orientation(Orientation::Horizontal);
    panel.Spacing(spacing);
    return panel;
}

Button action(Icon icon, std::wstring_view title, std::wstring_view id, std::function<void()> run) {
    auto button = ui::textButton(icon, title, L"SkTextButton", std::move(run));
    ui::describeElement(button, title);
    button.VerticalAlignment(VerticalAlignment::Center);
    setId(button, id);
    return button;
}

void Warning::show(std::wstring_view message) {
    if (text.Text() != message) {
        text.Text(hstring{message});
        if (!message.empty()) ui::announce(text, message);
    }
    setVisible(root, !message.empty());
}

void Form::heading(std::wstring_view title) {
    auto block = ui::text(title, L"SkTextStrong");
    block.Margin({0, 16, 0, 4});
    Automation::AutomationProperties::SetHeadingLevel(block, Automation::Peers::AutomationHeadingLevel::Level2);
    add(block);
}

TextBlock Form::note(std::wstring_view text, std::wstring_view style) {
    auto block = ui::text(text, style);
    block.Margin({0, 2, 0, 6});
    add(block);
    return block;
}

Warning Form::warning() {
    Warning result;
    result.root = line();
    result.root.Margin({0, 2, 0, 6});
    auto icon = makeIcon(Icon::Warning, 16);
    icon.VerticalAlignment(VerticalAlignment::Top);
    result.text = ui::text(L"");
    result.text.MaxWidth(440);
    result.root.Children().Append(icon);
    result.root.Children().Append(result.text);
    setVisible(result.root, false);
    add(result.root);
    return result;
}

Grid Form::row(const Label& label, FrameworkElement const& control, bool stacked) {
    Grid grid;
    grid.ColumnSpacing(16);
    grid.RowSpacing(8);
    grid.Padding({0, 8, 0, 8});
    ColumnDefinition wide;
    wide.Width({1, GridUnitType::Star});
    grid.ColumnDefinitions().Append(wide);
    if (stacked) {
        for (int i = 0; i < 2; ++i) {
            RowDefinition automatic;
            automatic.Height({0, GridUnitType::Auto});
            grid.RowDefinitions().Append(automatic);
        }
    } else {
        ColumnDefinition automatic;
        automatic.Width({0, GridUnitType::Auto});
        grid.ColumnDefinitions().Append(automatic);
    }

    auto caption = column(2);
    caption.VerticalAlignment(VerticalAlignment::Center);
    auto title = ui::text(label.title);
    caption.Children().Append(title);
    if (!label.hint.empty()) {
        caption.Children().Append(ui::text(label.hint, L"SkCaption"));
        Automation::AutomationProperties::SetHelpText(control, hstring{label.hint});
    }
    auto head = line(10);
    if (label.icon) {
        auto icon = makeIcon(*label.icon, 20);
        icon.VerticalAlignment(VerticalAlignment::Center);
        head.Children().Append(icon);
    }
    head.Children().Append(caption);
    // Горизонтальная панель не переносит строки: ширину подписи ограничиваем сами.
    caption.MaxWidth(stacked ? 480 : 300);
    grid.Children().Append(head);

    control.VerticalAlignment(VerticalAlignment::Center);
    control.HorizontalAlignment(stacked ? HorizontalAlignment::Left : HorizontalAlignment::Right);
    if (stacked) Grid::SetRow(control, 1);
    else Grid::SetColumn(control, 1);
    grid.Children().Append(control);

    Automation::AutomationProperties::SetLabeledBy(control, title);
    name(control, label.title);
    setId(control, label.id);
    add(grid);
    return grid;
}

ToggleSwitch Form::toggle(const Label& label, std::function<bool()> get, std::function<void(bool)> set) {
    ToggleSwitch box;
    box.MinWidth(0);
    box.MinHeight(36);
    box.OnContent(box_value(L"Вкл."));
    box.OffContent(box_value(L"Выкл."));
    row(label, box);
    const auto sync = [get](ToggleSwitch const& target) {
        const bool on = get();
        if (target.IsOn() != on) target.IsOn(on);
    };
    box.Toggled([get, set, sync](auto&& sender, auto&&) {
        const auto target = sender.template as<ToggleSwitch>();
        if (refreshing() || target.IsOn() == get()) return;
        set(target.IsOn());
        quietly([&] { sync(target); });  // действие могли не принять: вернуть фактическое состояние
    });
    watch([box, sync] { sync(box); });
    return box;
}

ComboBox Form::combo(const Label& label, const std::vector<std::wstring>& options, std::function<int()> get,
                     std::function<void(int)> set) {
    ComboBox box;
    box.MinWidth(220);
    box.MinHeight(36);
    for (const auto& option : options) box.Items().Append(box_value(hstring{option}));
    row(label, box);
    box.SelectionChanged([get, set](auto&& sender, auto&&) {
        const int index = sender.template as<ComboBox>().SelectedIndex();
        if (!refreshing() && index >= 0 && index != get()) set(index);
    });
    watch([box, get] {
        const int index = get();
        if (box.SelectedIndex() != index) box.SelectedIndex(index);
    });
    return box;
}

Slider Form::slider(const Label& label, const Range& range, std::function<double()> get,
                    std::function<void(double)> set) {
    Slider bar;
    bar.Minimum(range.min);
    bar.Maximum(range.max);
    bar.StepFrequency(range.step);
    bar.SmallChange(range.step);
    bar.Width(180);
    bar.MinHeight(36);
    bar.IsThumbToolTipEnabled(false);  // число стоит рядом, а подсказка бегунка каждый раз занимала бы новое окно
    auto shown = ui::text(L"");
    shown.MinWidth(56);
    shown.VerticalAlignment(VerticalAlignment::Center);
    auto pair = line(12);
    pair.Children().Append(bar);
    pair.Children().Append(shown);
    row(label, pair);
    name(bar, label.title);
    setId(bar, label.id);
    setId(pair, std::wstring(label.id) + L".row");
    const std::wstring unit(range.unit);
    const auto format = [unit](double value) {
        return hstring{std::to_wstring(std::llround(value)) + (unit.empty() ? L"" : L" " + unit)};
    };
    bar.ValueChanged([get, set, shown, format](auto&& sender, auto&&) {
        const double value = sender.template as<Slider>().Value();
        shown.Text(format(value));
        if (!refreshing() && std::abs(value - get()) > 0.01) set(value);
    });
    watch([bar, shown, get, format] {
        const double value = get();
        if (std::abs(bar.Value() - value) > 0.01) bar.Value(value);
        shown.Text(format(value));
    });
    return bar;
}

NumberBox Form::number(const Label& label, const Range& range, std::function<int()> get,
                       std::function<void(int)> set) {
    NumberBox box;
    box.Minimum(range.min);
    box.Maximum(range.max);
    box.SmallChange(range.step);
    box.SpinButtonPlacementMode(NumberBoxSpinButtonPlacementMode::Inline);
    box.MinWidth(140);
    box.MinHeight(36);
    row(label, box);
    box.ValueChanged([get, set](NumberBox const& sender, auto&&) {
        if (refreshing()) return;
        const double value = sender.Value();
        if (std::isnan(value)) {  // поле очистили: вернуть прежнее число
            quietly([&] { sender.Value(get()); });
            return;
        }
        const int whole = static_cast<int>(std::lround(value));
        if (whole != get()) set(whole);
    });
    watch([box, get] {
        const int value = get();
        if (box.Value() != value) box.Value(value);
    });
    return box;
}

void Form::segments(const Label& label, const std::vector<Choice>& choices, std::function<int()> get,
                    std::function<void(int)> set) {
    auto strip = line(4);
    std::vector<Primitives::ToggleButton> buttons;
    std::vector<FrameworkElement> marks;
    for (std::size_t i = 0; i < choices.size(); ++i) {
        const Choice& choice = choices[i];
        Primitives::ToggleButton button;
        button.Style(ui::style(L"SkIconToggle"));
        button.Padding({12, 8, 12, 8});
        auto content = line(8);
        if (choice.icon) content.Children().Append(makeIcon(*choice.icon, 16));
        auto text = TextBlock();
        text.Text(hstring{choice.title});
        content.Children().Append(text);
        auto mark = makeIcon(Icon::Check, 16);  // выбор виден не только по подложке
        content.Children().Append(mark);
        button.Content(content);
        const std::wstring full = std::wstring(label.title) + L": " + std::wstring(choice.title);
        ui::describeElement(button, full);
        setId(button, std::wstring(label.id) + L"." + std::wstring(choice.id));
        strip.Children().Append(button);
        buttons.push_back(button);
        marks.push_back(mark);
    }
    const auto sync = [get, marks](std::vector<Primitives::ToggleButton> const& all) {
        const int chosen = get();
        for (std::size_t i = 0; i < all.size(); ++i) {
            const bool on = static_cast<int>(i) == chosen;
            all[i].IsChecked(on);
            setVisible(marks[i], on);
        }
    };
    row(label, strip, true);
    for (std::size_t i = 0; i < buttons.size(); ++i) {
        buttons[i].Click([get, set, sync, strip, index = static_cast<int>(i)](auto&&, auto&&) {
            if (get() != index) set(index);
            std::vector<Primitives::ToggleButton> all;
            for (const auto& child : strip.Children()) all.push_back(child.template as<Primitives::ToggleButton>());
            quietly([&] { sync(all); });  // повторный щелчок не должен снимать выбор
        });
    }
    watch([buttons, sync] { sync(buttons); });
}

void Form::watch(std::function<void()> sync) {
    quietly(sync);
    watchers_.push_back(std::move(sync));
}

void Form::refresh() {
    quietly([this] {
        for (const auto& sync : watchers_) sync();
    });
}

bool Form::refreshing() { return quietDepth > 0; }

void Form::quietly(const std::function<void()>& change) {
    ++quietDepth;
    change();
    --quietDepth;
}

}  // namespace sk::prefs
