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

// Элемент справа от подписи или под ней во всю ширину строки.
void arrangeRow(Grid const& grid, FrameworkElement const& head, FrameworkElement const& control, bool below) {
    grid.RowSpacing(below ? 6 : 0);
    Grid::SetRow(control, below ? 1 : 0);
    Grid::SetColumn(control, below ? 0 : 1);
    Grid::SetColumnSpan(control, below ? 2 : 1);
    Grid::SetColumnSpan(head, below ? 2 : 1);
    control.HorizontalAlignment(below ? HorizontalAlignment::Left : HorizontalAlignment::Right);
}

void fitRow(Grid const& grid, FrameworkElement const& head, FrameworkElement const& control, double width,
            double room) {
    // Ряд внутри элемента: сам элемент или то, что лежит на подложке сегментов.
    auto strip = control.try_as<StackPanel>();
    double frame = 0;
    if (const auto track = control.try_as<Border>()) {
        strip = track.Child().try_as<StackPanel>();
        const auto padding = track.Padding();
        const auto edge = track.BorderThickness();
        frame = padding.Left + padding.Right + edge.Left + edge.Right;
    }
    const double natural = strip ? naturalWidth(strip) + frame : control.DesiredSize().Width;
    const bool below = natural + 16 + room > width;
    if (strip) turn(strip, below ? width - frame : natural);
    arrangeRow(grid, head, control, below);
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

Border Form::put(UIElement const& element, Slot kind) {
    if (!card_) {
        card_ = makeCard();
        host_.Children().Append(card_);
    }
    last_ = element;
    return addSlot(card_, element, kind);
}

void Form::heading(std::wstring_view title) {
    card_ = nullptr;
    auto block = ui::text(title, L"SkSettingsGroup");
    Automation::AutomationProperties::SetHeadingLevel(block, Automation::Peers::AutomationHeadingLevel::Level2);
    host_.Children().Append(block);
}

void Form::footer(std::wstring_view text) {
    card_ = nullptr;
    auto block = ui::text(text, L"SkCaption");
    block.Margin({4, 6, 4, 0});
    host_.Children().Append(block);
}

TextBlock Form::note(std::wstring_view text, std::wstring_view style) {
    auto block = ui::text(text, style);
    join(block);
    return block;
}

Warning Form::warning() {
    Warning result;
    Grid grid;  // значок и переносящийся текст при любой ширине
    grid.ColumnSpacing(8);
    ColumnDefinition automatic;
    automatic.Width({0, GridUnitType::Auto});
    grid.ColumnDefinitions().Append(automatic);
    ColumnDefinition wide;
    wide.Width({1, GridUnitType::Star});
    grid.ColumnDefinitions().Append(wide);
    auto icon = makeIcon(Icon::Warning, 16);
    icon.VerticalAlignment(VerticalAlignment::Top);
    result.text = ui::text(L"");
    Grid::SetColumn(result.text, 1);
    grid.Children().Append(icon);
    grid.Children().Append(result.text);
    result.root = column(0);
    result.root.Children().Append(grid);
    setVisible(result.root, false);
    join(result.root);
    return result;
}

Grid Form::row(const Label& label, FrameworkElement const& control, bool stacked) {
    Grid grid;
    grid.ColumnSpacing(16);
    grid.Padding({8, 6, 8, 6});
    grid.Margin({-8, 0, -8, 0});  // подсветка строки чуть шире текста
    grid.CornerRadius({8, 8, 8, 8});
    ColumnDefinition wide;
    wide.Width({1, GridUnitType::Star});
    grid.ColumnDefinitions().Append(wide);
    ColumnDefinition automatic;
    automatic.Width({0, GridUnitType::Auto});
    grid.ColumnDefinitions().Append(automatic);
    for (int i = 0; i < 2; ++i) {
        RowDefinition part;
        part.Height({0, GridUnitType::Auto});
        grid.RowDefinitions().Append(part);
    }

    auto caption = column(2);
    caption.VerticalAlignment(VerticalAlignment::Center);
    auto title = ui::text(label.title);
    caption.Children().Append(title);
    if (!label.hint.empty()) {
        caption.Children().Append(ui::text(label.hint, L"SkCaption"));
        Automation::AutomationProperties::SetHelpText(control, hstring{label.hint});
    }
    Grid head;  // значок и переносящаяся подпись; 36 + поля строки = 48
    head.MinHeight(36);
    head.ColumnSpacing(10);
    ColumnDefinition mark;
    mark.Width({0, GridUnitType::Auto});
    head.ColumnDefinitions().Append(mark);
    ColumnDefinition rest;
    rest.Width({1, GridUnitType::Star});
    head.ColumnDefinitions().Append(rest);
    if (label.icon) {
        auto icon = makeIcon(*label.icon, 20);
        icon.VerticalAlignment(VerticalAlignment::Center);
        head.Children().Append(icon);
    }
    Grid::SetColumn(caption, 1);
    head.Children().Append(caption);
    grid.Children().Append(head);

    control.VerticalAlignment(VerticalAlignment::Center);
    grid.Children().Append(control);
    arrangeRow(grid, head, control, stacked);

    if (!label.id.empty()) {
        if (label.spoken.empty()) Automation::AutomationProperties::SetLabeledBy(control, title);
        name(control, label.spoken.empty() ? label.title : label.spoken);
        setId(control, label.id);
    }
    const Border slot = put(grid, Slot::Row);
    if (!stacked && !control.try_as<ToggleSwitch>()) {
        const double room = label.icon ? 200 : 170;  // меньше этого подписи рядом с элементом тесно
        onWidth(slot, control,
                [whole = winrt::make_weak(grid), left = winrt::make_weak(head), right = winrt::make_weak(control),
                 room](double width) {
                    const auto target = whole.get();
                    const auto caption = left.get();
                    const auto element = right.get();
                    if (target && caption && element) fitRow(target, caption, element, width, room);
                });
    }
    return grid;
}

void Form::switchRow(const Label& label, ToggleSwitch const& box) { rowToggles(row(label, box), box); }

ToggleSwitch Form::toggle(const Label& label, std::function<bool()> get, std::function<void(bool)> set) {
    ToggleSwitch box = makeSwitch();
    switchRow(label, box);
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

ComboBox Form::choice(const std::vector<std::wstring>& options, std::function<int()> get,
                      std::function<void(int)> set) {
    ComboBox box;
    box.MinHeight(36);
    for (const auto& option : options) box.Items().Append(box_value(hstring{option}));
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

ComboBox Form::combo(const Label& label, const std::vector<std::wstring>& options, std::function<int()> get,
                     std::function<void(int)> set) {
    auto box = choice(options, std::move(get), std::move(set));
    box.MinWidth(220);
    row(label, box);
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
    bar.HorizontalAlignment(HorizontalAlignment::Left);  // в столбике заданная ширина иначе встаёт по центру
    bar.MinHeight(36);
    bar.IsThumbToolTipEnabled(false);  // число стоит рядом, а подсказка бегунка каждый раз занимала бы новое окно
    auto shown = ui::text(L"");
    shown.MinWidth(56);
    shown.VerticalAlignment(VerticalAlignment::Center);
    auto pair = line(12);
    pair.Children().Append(bar);
    pair.Children().Append(shown);
    row({.title = label.title, .id = label.id, .hint = label.hint, .icon = label.icon}, pair);
    name(bar, label.spoken.empty() ? label.title : label.spoken);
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

NumberBox Form::spin(const Range& range, std::function<int()> get, std::function<void(int)> set) {
    NumberBox box;
    box.Minimum(range.min);
    box.Maximum(range.max);
    box.SmallChange(range.step);
    box.SpinButtonPlacementMode(NumberBoxSpinButtonPlacementMode::Inline);
    box.MinHeight(36);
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

// Сегменты на общей подложке. Выбранный виден по подложке и черте, а не только по цвету.
void Form::segments(const Label& label, const std::vector<Choice>& choices, std::function<int()> get,
                    std::function<void(int)> set) {
    auto strip = line(2);
    const auto sync = [get](StackPanel const& all) {
        const int chosen = get();
        int index = 0;
        for (const auto& child : all.Children()) child.as<Primitives::ToggleButton>().IsChecked(index++ == chosen);
    };
    for (std::size_t i = 0; i < choices.size(); ++i) {
        const Choice& choice = choices[i];
        Primitives::ToggleButton button;
        button.Style(ui::style(L"SkSettingsSegment"));
        auto content = line(8);
        if (choice.icon) content.Children().Append(makeIcon(*choice.icon, 16));
        TextBlock text;  // без стиля: цвет задаёт шаблон сегмента
        text.Text(hstring{choice.title});
        content.Children().Append(text);
        button.Content(content);
        const std::wstring full =
            std::wstring(label.spoken.empty() ? label.title : label.spoken) + L": " + std::wstring(choice.title);
        ui::describeElement(button, full);
        setId(button, std::wstring(label.id) + L"." + std::wstring(choice.id));
        button.Click([get, set, sync, owner = winrt::make_weak(strip), index = static_cast<int>(i)](auto&&, auto&&) {
            if (get() != index) set(index);
            if (const auto all = owner.get()) quietly([&] { sync(all); });  // повторный щелчок не снимает выбор
        });
        strip.Children().Append(button);
    }
    Border track;
    track.Style(ui::style(L"SkSegmentTrack"));
    track.Child(strip);
    row(label, track);
    watch([strip, sync] { sync(strip); });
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
