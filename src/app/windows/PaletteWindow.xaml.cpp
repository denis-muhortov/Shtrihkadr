#include "pch.h"
#include "PaletteWindow.xaml.h"
#if __has_include("PaletteWindow.g.cpp")
#include "PaletteWindow.g.cpp"
#endif

#include <algorithm>
#include <cmath>

#include "../controls/ui_kit.h"
#include "../overlay/ink_controller.h"
#include "palette_menus.h"

namespace winrt::Shtrihkadr::implementation {
namespace {

using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;
using sk::InkTool;

constexpr int kHoldMs = 500;

void display(UIElement const& element, bool visible) {
    element.Visibility(visible ? Visibility::Visible : Visibility::Collapsed);
}

void identify(DependencyObject const& element, std::wstring_view id) {
    Automation::AutomationProperties::SetAutomationId(element, hstring{id});
}

}  // namespace

void PaletteWindow::wire(HWND owner) {
    owner_ = owner;
    hold_ = Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread().CreateTimer();
    hold_.Interval(std::chrono::milliseconds(kHoldMs));
    hold_.IsRepeating(false);
    hold_.Tick([weak = get_weak()](auto&&, auto&&) {
        if (const auto self = weak.get(); self && self->held_) self->showMenu(self->heldMenu_, self->held_);
    });

    const Primitives::ToggleButton tools[] = {PenTool(),     MarkerTool(), ArrowTool(),  LineTool(),  RectangleTool(),
                                              EllipseTool(), TextTool(),   SelectTool(), EraserTool()};
    for (std::size_t i = 0; i < sk::palette::kTools.size(); ++i) {
        const auto& entry = sk::palette::kTools[i];
        identify(tools[i], entry.id);
        sk::ui::describeElement(tools[i], entry.title);
        tools[i].Click([this, tool = entry.tool](auto&&, auto&&) {
            sk::app().ink().setTool(tool);
            apply();  // переключатель меняет отметку сам, показываем фактический инструмент
        });
    }
    wireMenu(PenTool(), Menu::Brushes, false);
    wireMenu(MarkerTool(), Menu::Brushes, false);
    for (const auto& shape : {ArrowTool(), LineTool(), RectangleTool(), EllipseTool()})
        wireMenu(shape, Menu::Shapes, false);
    wireMenu(TextTool(), Menu::Sizes, false);
    wireMenu(ShapesButton(), Menu::Shapes, true);
    wireMenu(ColorButton(), Menu::Colors, true);
    wireMenu(WidthButton(), Menu::Widths, true);
    wireMenu(SizeButton(), Menu::Sizes, true);
    identify(ShapesButton(), L"InkShapes");
    identify(ColorButton(), L"InkColor");
    identify(WidthButton(), L"InkWidth");
    identify(SizeButton(), L"InkSize");

    identify(CursorTool(), L"InkCursor");
    sk::ui::describeElement(CursorTool(), L"Обычный курсор", L"Esc");
    CursorTool().Click([](auto&&, auto&&) { sk::app().ink().setTool(InkTool::Cursor); });
    identify(FillToggle(), L"InkFill");
    sk::ui::describeElement(FillToggle(), L"Заливка фигур");
    FillToggle().Click([this](auto&&, auto&&) {
        sk::app().ink().setFilled(!sk::app().ink().style().filled);
        apply();
    });
    identify(UndoButton(), L"InkUndo");
    sk::ui::describeElement(UndoButton(), L"Отменить", L"Ctrl+Z");
    UndoButton().Click([](auto&&, auto&&) { sk::app().ink().undo(); });
    identify(RedoButton(), L"InkRedo");
    sk::ui::describeElement(RedoButton(), L"Повторить", L"Ctrl+Y");
    RedoButton().Click([](auto&&, auto&&) { sk::app().ink().redo(); });
    identify(ClearButton(), L"InkClear");
    sk::ui::describeElement(ClearButton(), L"Очистить рисунки");
    ClearButton().Click([](auto&&, auto&&) { sk::app().ink().clear(); });
}

// Контекстное меню, долгое нажатие пальцем или пером и, отдельно, долгое нажатие мышью.
void PaletteWindow::wireMenu(Primitives::ButtonBase const& button, Menu menu, bool onClick) {
    if (onClick) {
        button.Click([this, menu](winrt::Windows::Foundation::IInspectable const& sender, auto&&) {
            apply();
            const auto anchor = sender.as<FrameworkElement>();
            if (!sk::ui::closedNow(anchor)) showMenu(menu, anchor);
        });
        return;
    }
    button.ContextRequested([this, menu](UIElement const& sender, Input::ContextRequestedEventArgs const& args) {
        args.Handled(true);
        hold_.Stop();
        showMenu(menu, sender.as<FrameworkElement>());
    });
    const Input::PointerEventHandler press{
        [this, menu](winrt::Windows::Foundation::IInspectable const& sender, Input::PointerRoutedEventArgs const& args) {
            if (args.Pointer().PointerDeviceType() != Microsoft::UI::Input::PointerDeviceType::Mouse) return;
            held_ = sender.as<FrameworkElement>();
            if (!args.GetCurrentPoint(held_).Properties().IsLeftButtonPressed()) return;
            heldMenu_ = menu;
            hold_.Start();
        }};
    const Input::PointerEventHandler release{[this](auto&&, auto&&) { hold_.Stop(); }};
    // Кнопка помечает нажатия обработанными, поэтому подписка через AddHandler.
    button.AddHandler(UIElement::PointerPressedEvent(), box_value(press), true);
    button.AddHandler(UIElement::PointerReleasedEvent(), box_value(release), true);
    button.AddHandler(UIElement::PointerExitedEvent(), box_value(release), true);
    button.AddHandler(UIElement::PointerCaptureLostEvent(), box_value(release), true);
}

void PaletteWindow::showMenu(Menu menu, FrameworkElement const& anchor) {
    switch (menu) {
    case Menu::Brushes: sk::palette::showBrushes(anchor, owner_); break;
    case Menu::Shapes: sk::palette::showShapes(anchor, owner_); break;
    case Menu::Colors: sk::palette::showColors(anchor, owner_); break;
    case Menu::Widths: sk::palette::showWidths(anchor, owner_); break;
    case Menu::Sizes: sk::palette::showSizes(anchor, owner_); break;
    }
}

void PaletteWindow::apply() {
    const auto& ink = sk::app().ink();
    const InkTool tool = ink.tool();
    const sk::InkStyle style = ink.style();
    if (sk::palette::isShape(tool)) shape_ = tool;

    const Primitives::ToggleButton tools[] = {PenTool(),     MarkerTool(), ArrowTool(),  LineTool(),  RectangleTool(),
                                              EllipseTool(), TextTool(),   SelectTool(), EraserTool()};
    for (std::size_t i = 0; i < sk::palette::kTools.size(); ++i)
        tools[i].IsChecked(sk::palette::kTools[i].tool == tool);

    ShapesButton().IsChecked(sk::palette::isShape(tool));
    if (const auto* entry = sk::palette::findTool(shape_)) {
        const auto glyph = to_hstring(sk::iconInfo(entry->icon).file);
        if (ShapesIcon().Glyph() != glyph) ShapesIcon().Glyph(glyph);
        sk::ui::describeElement(ShapesButton(), L"Фигуры: " + std::wstring(entry->title));
    }

    ColorDot().Fill(sk::palette::colorBrush(style.color));
    sk::ui::describeElement(ColorButton(), L"Цвет: " + sk::palette::colorName(style.color));
    const long width = std::lround(style.width);
    WidthSample().Height(static_cast<double>(std::clamp(width, 1L, 12L)));
    sk::ui::describeElement(WidthButton(), L"Толщина линии: " + std::to_wstring(width));
    FillToggle().IsChecked(style.filled);
    const std::wstring size = std::to_wstring(std::lround(style.fontSize));
    if (std::wstring_view{SizeText().Text()} != size) SizeText().Text(hstring{size});
    sk::ui::describeElement(SizeButton(), L"Размер текста: " + size);

    display(ColorButton(), tool != InkTool::Eraser);
    display(WidthButton(), tool != InkTool::Eraser && tool != InkTool::Text);
    display(FillToggle(), tool == InkTool::Rectangle || tool == InkTool::Ellipse);
    display(SizeButton(), tool == InkTool::Text);
    UndoButton().IsEnabled(ink.canUndo());
    RedoButton().IsEnabled(ink.canRedo());
    ClearButton().IsEnabled(!ink.empty());
    arrange(fold_);
}

void PaletteWindow::arrange(int fold) {
    fold_ = fold;
    for (const auto& shape : {ArrowTool(), LineTool(), RectangleTool(), EllipseTool()}) display(shape, fold < 1);
    display(ShapesButton(), fold >= 1);
    const bool rows = fold >= 2;
    Row().Orientation(rows ? Orientation::Vertical : Orientation::Horizontal);
    display(ToolsDivider(), !rows);
}

}  // namespace winrt::Shtrihkadr::implementation
