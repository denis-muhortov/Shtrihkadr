#include "pch.h"
#include "menu_window.h"

#include <algorithm>
#include <cmath>

#include "../../core/ui/panel_layout.h"
#include "../../engine/platform/monitors.h"
#include "../controls/ui_kit.h"

namespace sk {
namespace {

using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using winrt::hstring;
using winrt::Windows::System::VirtualKey;

constexpr SizeI kEstimate{280, 320};  // до первого измерения
constexpr double kMinWidth = 264, kMaxWidth = 380;
constexpr int kGap = 8;               // до панели, логические пиксели

void identify(UIElement const& element, const std::wstring& id) {
    Automation::AutomationProperties::SetAutomationId(element, hstring{id});
}

// Значок, подпись и то, что стоит справа: сочетание, галочка или стрелка.
Grid face(const MenuRow& row, UIElement const& right) {
    Grid grid;
    grid.ColumnSpacing(12);
    for (const GridUnitType unit : {GridUnitType::Auto, GridUnitType::Star, GridUnitType::Auto}) {
        ColumnDefinition column;
        column.Width({1, unit});
        grid.ColumnDefinitions().Append(column);
    }
    const auto icon = makeIcon(row.icon, 18);
    icon.VerticalAlignment(VerticalAlignment::Center);
    grid.Children().Append(icon);
    TextBlock title;  // без стиля: цвет наследуется от кнопки
    title.Text(hstring{row.title});
    title.TextTrimming(TextTrimming::CharacterEllipsis);
    title.VerticalAlignment(VerticalAlignment::Center);
    Grid::SetColumn(title, 1);
    grid.Children().Append(title);
    if (right) {
        Grid::SetColumn(right.as<FrameworkElement>(), 2);
        grid.Children().Append(right);
    }
    return grid;
}

void stretch(Control const& button) {
    button.HorizontalAlignment(HorizontalAlignment::Stretch);
    button.HorizontalContentAlignment(HorizontalAlignment::Stretch);
    button.Padding({10, 8, 10, 8});
}

RectI onScreen(FrameworkElement const& element, HWND window) {
    const double scale = element.XamlRoot().RasterizationScale();
    const auto at = element.TransformToVisual(nullptr).TransformPoint({0, 0});
    POINT origin{};
    ClientToScreen(window, &origin);
    const auto px = [scale](double value) { return static_cast<int>(std::lround(value * scale)); };
    return {origin.x + px(at.X), origin.y + px(at.Y), px(element.ActualWidth()), px(element.ActualHeight())};
}

}  // namespace

MenuWindow::MenuWindow() {
    window_.Title(L"Штрихкадр · Меню");
    root_.Padding({12, 12, 12, 12});
    card_.CornerRadius({14, 14, 14, 14});
    card_.BorderThickness({1, 1, 1, 1});
    card_.Padding({6, 6, 6, 6});
    card_.MinWidth(kMinWidth);
    card_.MaxWidth(kMaxWidth);
    card_.HorizontalAlignment(HorizontalAlignment::Left);
    card_.VerticalAlignment(VerticalAlignment::Top);
    list_.Spacing(2);
    scroller_.HorizontalScrollBarVisibility(ScrollBarVisibility::Disabled);
    scroller_.VerticalScrollBarVisibility(ScrollBarVisibility::Auto);
    scroller_.Content(list_);
    card_.Child(scroller_);
    root_.Children().Append(card_);
    window_.Content(root_);

    FloatingWindow::Options options;
    options.radius = 14;
    host_ = std::make_unique<FloatingWindow>(window_, options);
    card_.Shadow(Media::ThemeShadow());
    card_.Translation({0, 0, 16});
    theme_ = std::make_unique<ThemeLink>(root_, life_.wrap([this] { paint(); }));
    touch_ = std::make_unique<ui::TouchLink>(root_);
    paint();

    // Раньше самих строк: ползунок и прокрутка забрали бы стрелки себе.
    root_.PreviewKeyDown(life_.wrap([this](auto&&, Input::KeyRoutedEventArgs const& args) {
        if (arrow(args.Key())) args.Handled(true);
    }));
    card_.Loaded(life_.wrap([this](auto&&, auto&&) {
        if (!visible()) return;
        relayout();
        focusFirst();
    }));
    host_->closeRequested = life_.wrap([this] { close(); });
    // Отложенно: сообщение о деактивации приходит посреди переключения окон.
    host_->deactivated = life_.wrap([this] {
        app().post(life_.wrap([this] {
            if (visible() && GetForegroundWindow() != host_->hwnd()) close();
        }));
    });
    host_->dpiChanged = life_.wrap([this] { app().post(life_.wrap([this] {
        if (visible()) relayout();
    })); });
    token_ = app().subscribe([this](AppChange change) { changed(change); });
}

MenuWindow::~MenuWindow() {
    app().unsubscribe(token_);
    life_.end();
    host_->closeRequested = nullptr;
    host_->deactivated = nullptr;
    host_->dpiChanged = nullptr;
    host_->hide();
}

void MenuWindow::paint() {
    card_.Background(ui::brush(root_, L"SkSurfaceBrush"));
    card_.BorderBrush(ui::brush(root_, L"SkSurfaceStrokeBrush"));
}

void MenuWindow::open(PanelPopup kind, std::wstring_view name, const std::vector<MenuRow>& rows,
                      FrameworkElement const& anchor, HWND owner) {
    kind_ = kind;
    mode_ = app().state().mode;
    anchor_ = winrt::make_weak(anchor);
    owner_ = owner;
    if (const HWND front = GetForegroundWindow(); front != host_->hwnd()) before_ = front;
    stops_.clear();
    marks_.clear();
    list_.Children().Clear();
    fill(list_, rows);
    refresh();
    Automation::AutomationProperties::SetName(list_, hstring{name});
    scroller_.ChangeView(nullptr, 0.0, nullptr, true);

    // С клавиатуры виден контур фокуса, после щелчка мышью он лишний. До показа: потом фокус панели уже потерян.
    const auto control = anchor.try_as<Control>();
    keyboard_ = control && control.FocusState() == FocusState::Keyboard;
    relayout();
    host_->show(true);
    relayout();
    const RectI panel = app().windows().panelRect();
    ui::slideIn(card_, host_->card().y >= panel.y ? -6 : 6);  // выезжает из-под панели
    app().setPopup(kind_, true);
    wantFocus_ = true;
    focusFirst();
    app().post(life_.wrap([this] { focusFirst(); }));
}

void MenuWindow::focusFirst() {
    if (!wantFocus_ || !visible()) return;
    card_.UpdateLayout();  // строку только что добавили, без раскладки фокус она не примет
    for (const auto& stop : stops_) {
        if (!stop.IsEnabled() || !stop.Focus(keyboard_ ? FocusState::Keyboard : FocusState::Programmatic)) continue;
        wantFocus_ = false;
        return;
    }
}

void MenuWindow::close(bool toPanel) {
    if (!visible()) return;
    // Ввод передаётся, пока окно ещё на переднем плане: потом Windows этого не разрешит.
    if (GetForegroundWindow() == host_->hwnd()) {
        const bool back = !toPanel && before_ && IsWindowVisible(before_);
        const HWND next = back ? before_ : owner_;
        SetForegroundWindow(next);
        const auto anchor = anchor_.get();
        if (const auto control = anchor ? anchor.try_as<Control>() : nullptr; control && next == owner_)
            control.Focus(FocusState::Programmatic);
    }
    host_->hide();
    app().setPopup(kind_, false);
}

void MenuWindow::fill(StackPanel const& list, const std::vector<MenuRow>& rows) {
    for (const MenuRow& row : rows) {
        switch (row.kind) {
        case MenuRow::Kind::Separator: {
            Border line;
            line.Height(1);
            line.Margin({10, 4, 10, 4});
            line.Background(ui::brush(root_, L"SkDividerBrush"));
            list.Children().Append(line);
            break;
        }
        case MenuRow::Kind::Element:
            list.Children().Append(row.element);
            break;
        case MenuRow::Kind::Group:
            addGroup(list, row);
            break;
        default:
            list.Children().Append(makeRow(row));
            break;
        }
    }
}

Control MenuWindow::makeRow(const MenuRow& row) {
    const bool marked = row.kind == MenuRow::Kind::Toggle || row.kind == MenuRow::Kind::Choice;
    if (marked) {
        ToggleButton button;
        button.Style(ui::style(L"SkIconToggle"));
        const auto sign = makeIcon(Icon::Check, 16);
        sign.VerticalAlignment(VerticalAlignment::Center);
        button.Content(face(row, sign));
        button.Click(life_.wrap([this, run = row.run](auto&&, auto&&) {
            if (run) run();
            refresh();  // отметку кнопка меняет сама, а показать надо то, что получилось
        }));
        marks_.push_back({button, sign, row.checked});
        stretch(button);
        button.IsEnabled(row.enabled);
        identify(button, row.id);
        Automation::AutomationProperties::SetName(button, hstring{row.title});
        stops_.push_back(button);
        return button;
    }
    Button button;
    button.Style(ui::style(L"SkIconButton"));
    UIElement right{nullptr};
    if (!row.keys.empty()) {
        TextBlock keys;
        keys.Text(hstring{row.keys});
        keys.FontSize(12);
        keys.Opacity(0.72);
        keys.VerticalAlignment(VerticalAlignment::Center);
        right = keys;
        Automation::AutomationProperties::SetAcceleratorKey(button, hstring{row.keys});
    }
    button.Content(face(row, right));
    button.Click(life_.wrap([this, run = row.run](auto&&, auto&&) {
        close(true);
        // После закрытия: команда может открыть своё окно, и ввод должен остаться у него.
        if (run) app().post(run);
    }));
    stretch(button);
    button.IsEnabled(row.enabled);
    identify(button, row.id);
    Automation::AutomationProperties::SetName(button, hstring{row.title});
    stops_.push_back(button);
    return button;
}

void MenuWindow::addGroup(StackPanel const& list, const MenuRow& row) {
    Button head;
    head.Style(ui::style(L"SkIconButton"));
    const auto arrow = makeIcon(Icon::ChevronDown, 16);
    arrow.VerticalAlignment(VerticalAlignment::Center);
    head.Content(face(row, arrow));
    stretch(head);
    identify(head, row.id);
    Automation::AutomationProperties::SetName(head, hstring{row.title});
    stops_.push_back(head);
    list.Children().Append(head);

    StackPanel inner;
    inner.Spacing(2);
    inner.Margin({18, 0, 0, 0});
    inner.Visibility(Visibility::Collapsed);
    fill(inner, row.rows);
    list.Children().Append(inner);
    head.Click(life_.wrap([this, weakInner = winrt::make_weak(inner), weakArrow = winrt::make_weak(arrow)](auto&&, auto&&) {
        const auto rows = weakInner.get();
        const auto sign = weakArrow.get();
        if (!rows || !sign) return;
        const bool opening = rows.Visibility() == Visibility::Collapsed;
        rows.Visibility(opening ? Visibility::Visible : Visibility::Collapsed);
        ui::turnTo(sign, opening ? 180 : 0);
        relayout();
        if (opening) ui::slideIn(rows, -4);
    }));
}

void MenuWindow::refresh() {
    for (const Mark& mark : marks_) {
        const bool on = mark.checked && mark.checked();
        mark.button.IsChecked(on);
        mark.sign.Opacity(on ? 1 : 0);
    }
}

void MenuWindow::step(int by) {
    const int count = static_cast<int>(stops_.size());
    if (count == 0) return;
    int at = by > 0 ? -1 : count;
    for (int i = 0; i < count; ++i)
        if (ui::holdsFocus(stops_[static_cast<std::size_t>(i)])) at = i;
    for (int tried = 0; tried < count; ++tried) {
        at = (at + by + count) % count;
        const auto& stop = stops_[static_cast<std::size_t>(at)];
        // Строка свёрнутой группы фокус не примет, идём дальше.
        const auto group = Media::VisualTreeHelper::GetParent(stop).try_as<UIElement>();
        if (group && group.Visibility() == Visibility::Collapsed) continue;
        if (!stop.IsEnabled() || !stop.Focus(FocusState::Keyboard)) continue;
        stop.StartBringIntoView();
        return;
    }
}

bool MenuWindow::arrow(VirtualKey key) {
    switch (key) {
    case VirtualKey::Escape: close(); return true;
    case VirtualKey::Down: step(1); return true;
    case VirtualKey::Up: step(-1); return true;
    default: return false;
    }
}

void MenuWindow::changed(AppChange change) {
    if (!visible()) return;
    // Состав пунктов зависит от того, идёт ли запись.
    if (has(change, AppChange::Mode) && app().state().mode != mode_) {
        close();
        return;
    }
    if (has(change, AppChange::Settings | AppChange::Audio | AppChange::Panel | AppChange::Mode)) refresh();
    if (has(change, AppChange::Display | AppChange::Theme)) relayout();
}

void MenuWindow::relayout() {
    const auto anchor = anchor_.get();
    if (!anchor || !anchor.XamlRoot()) return;
    const RectI panel = app().windows().panelRect();
    const auto monitors = monitorAreas(enumerateMonitors());
    const MonitorArea* area = monitorAt(monitors, {panel.x + panel.w / 2, panel.y + panel.h / 2});
    if (!area || panel.empty()) return;
    const unsigned dpi = area->dpi;
    const int gap = toPhysical(kGap, dpi);
    const int space = std::max(area->work.bottom() - panel.bottom(), panel.y - area->work.y) - 2 * gap;

    ui::applyTouch(card_);  // строки только что появились
    scroller_.MaxHeight(INFINITY);
    SizeI size = host_->measure(card_);
    const int excess = size.h - static_cast<int>(toLogical(space, dpi));
    if (excess > 0) {
        scroller_.MaxHeight(std::max(120.0, static_cast<double>(scroller_.DesiredSize().Height) - excess));
        size = host_->measure(card_);
    }
    if (size.w <= 0 || size.h <= 0) size = kEstimate;
    const RectI rect = placeCard(*area, panel, {toPhysical(size.w, dpi), toPhysical(size.h, dpi)},
                                 onScreen(anchor, owner_).x, gap);
    host_->place(rect);
    // Перенос на монитор с другим масштабом меняет поле тени: ставим повторно уже с его DPI.
    host_->place(rect);
}

}  // namespace sk
