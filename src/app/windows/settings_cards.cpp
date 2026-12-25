#include "pch.h"
#include "settings_cards.h"

#include <algorithm>
#include <memory>

#include "../../engine/platform/journal.h"
#include "../model/app_controller.h"
#include "settings_rows.h"

namespace sk::prefs {
namespace {

using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;

constexpr int kPassLimit = 30;  // перестановок одной строки за одну раскладку окна

void tidy(Border const& card) {
    bool first = true;
    for (const auto& child : card.Child().as<StackPanel>().Children()) {
        const auto slot = child.as<Border>();
        if (slot.Visibility() != Visibility::Visible) continue;
        const auto kind = static_cast<Slot>(winrt::unbox_value<int>(slot.Tag()));
        slot.BorderThickness({0, first || kind == Slot::Joined ? 0.0 : 1.0, 0, 0});
        const double top = kind == Slot::Block || (kind == Slot::Joined && first) ? 8.0 : 0.0;
        slot.Padding({0, top, 0, kind == Slot::Row ? 0.0 : 8.0});
        first = false;
    }
    setVisible(card, !first);
}

}  // namespace

Border makeCard() {
    Border card;
    card.Style(ui::style(L"SkSettingsCard"));
    card.Child(StackPanel());
    return card;
}

Border addSlot(Border const& card, UIElement const& element, Slot kind) {
    Border slot;
    slot.Style(ui::style(L"SkSettingsSlot"));
    slot.Tag(winrt::box_value(static_cast<int>(kind)));
    slot.Child(element);
    slot.Visibility(element.Visibility());
    element.RegisterPropertyChangedCallback(
        UIElement::VisibilityProperty(),
        [owner = winrt::make_weak(card), holder = winrt::make_weak(slot)](DependencyObject const& sender, auto&&) {
            const auto row = holder.get();
            const auto whole = owner.get();
            if (!row || !whole) return;
            row.Visibility(sender.as<UIElement>().Visibility());
            tidy(whole);
        });
    card.Child().as<StackPanel>().Children().Append(slot);
    tidy(card);
    return slot;
}

void onWidth(FrameworkElement const& parent, FrameworkElement const& element, std::function<void(double)> place) {
    // Перестановка меняет размер и снова приводит сюда. Обычно хватает двух-трёх раз. Если раскладка не сходится,
    // WinUI на 250-м проходе закрывает программу, поэтому останавливаемся раньше и пишем в журнал.
    // Счёт обнуляет отложенный вызов: он выполнится, только когда раскладка закончится.
    // Ширину берём у родителя: ряд, который не поместился, сам растянут по содержимому.
    const auto run = [owner = winrt::make_weak(parent), place = std::move(place),
                      passes = std::make_shared<int>(0)](auto&&, auto&&) {
        const auto box = owner.get();
        if (!box || box.ActualWidth() <= 0) return;
        if (++*passes == 1) app().post([passes] { *passes = 0; });
        if (*passes > kPassLimit) {
            if (*passes == kPassLimit + 1) journal("settings.layout", "stopped");
            return;
        }
        place(box.ActualWidth());
    };
    parent.SizeChanged(run);
    element.SizeChanged(run);
}

double naturalWidth(StackPanel const& line) {
    double total = 0;
    int count = 0;
    for (const auto& child : line.Children()) {
        if (child.Visibility() != Visibility::Visible) continue;
        total += child.DesiredSize().Width;
        ++count;
    }
    return total + line.Spacing() * std::max(0, count - 1);
}

void turn(StackPanel const& line, double width) {
    // Одиночный элемент столбиком не ставим: его ширина там обрезается до доступной, и ряд переворачивался бы без конца.
    int shown = 0;
    for (const auto& child : line.Children()) shown += child.Visibility() == Visibility::Visible;
    const bool wide = shown > 1 && naturalWidth(line) > width + 0.5;
    const auto wanted = wide ? Orientation::Vertical : Orientation::Horizontal;
    if (line.Orientation() != wanted) line.Orientation(wanted);
}

Border wrapping(StackPanel const& line) {
    Border holder;
    holder.Child(line);
    onWidth(holder, line, [weak = winrt::make_weak(line)](double width) {
        if (const auto target = weak.get()) turn(target, width);
    });
    return holder;
}

ToggleSwitch makeSwitch() {
    ToggleSwitch box;
    box.MinWidth(0);
    box.MinHeight(36);
    box.OnContent(winrt::box_value(L""));
    box.OffContent(winrt::box_value(L""));
    box.Margin({0, 0, -12, 0});  // под пустую подпись шаблон всё равно оставляет 12 пикселей
    return box;
}

void rowToggles(Grid const& row, ToggleSwitch const& box) {
    // Подложка есть и в покое: щелчок ловится и между элементами. Тема строки известна только после загрузки.
    const auto rest = [](auto&& sender, auto&&) {
        const auto grid = sender.template as<Grid>();
        grid.Background(ui::brush(grid, L"SkClearBrush"));
    };
    rest(row, nullptr);
    row.Loaded(rest);
    row.ActualThemeChanged(rest);
    const auto weak = winrt::make_weak(box);
    row.PointerEntered([weak](auto&& sender, auto&&) {
        const auto target = weak.get();
        const auto grid = sender.template as<Grid>();
        if (target && target.IsEnabled()) grid.Background(ui::brush(grid, L"SkHoverBrush"));
    });
    row.PointerExited(rest);
    row.Tapped([weak](auto&& sender, Input::TappedRoutedEventArgs const& e) {
        const auto target = weak.get();
        if (!target || !target.IsEnabled()) return;
        const auto self = sender.template as<DependencyObject>();
        const auto own = target.template as<DependencyObject>();
        auto node = e.OriginalSource().try_as<DependencyObject>();
        while (node && node != self) {
            if (node == own) return;
            node = Media::VisualTreeHelper::GetParent(node);
        }
        e.Handled(true);
        target.IsOn(!target.IsOn());
    });
}

void reveal(UIElement const& element, bool visible) {
    const bool was = element.Visibility() == Visibility::Visible;
    setVisible(element, visible);
    if (was || !visible) return;
    const auto framed = element.try_as<FrameworkElement>();
    if (framed && framed.IsLoaded()) ui::slideIn(element);
}

}  // namespace sk::prefs
