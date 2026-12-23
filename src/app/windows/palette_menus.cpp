#include "pch.h"
#include "palette_menus.h"

#include <algorithm>
#include <cmath>

#include "../controls/ui_kit.h"
#include "../model/app_controller.h"
#include "../overlay/ink_controller.h"

namespace sk::palette {
namespace {

using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using winrt::hstring;

struct Swatch {
    std::uint32_t argb;
    const wchar_t* name;
};
// Те же цвета, что предлагают настройки рисунков.
constexpr std::array<Swatch, 8> kSwatches{{
    {0xFFFFDF88, L"Жёлтый"}, {0xFFFF8974, L"Коралловый"}, {0xFFBF383C, L"Красный"}, {0xFF92E2C5, L"Мятный"},
    {0xFF157362, L"Бирюзовый"}, {0xFF3D8BFF, L"Синий"}, {0xFFFFFFFF, L"Белый"}, {0xFF18332F, L"Тёмный"},
}};

void open(MenuFlyout const& menu, FrameworkElement const& anchor, HWND owner) {
    const HWND before = GetForegroundWindow();
    SetForegroundWindow(owner);  // без этого меню не закрывается щелчком мимо
    menu.Closed([before, owner](auto&&, auto&&) {
        if (before && before != owner && IsWindow(before) && IsWindowVisible(before)) SetForegroundWindow(before);
    });
    menu.ShowAt(anchor);
}

template <class Item>
void add(MenuFlyout const& menu, Item const& item, std::wstring const& id) {
    Automation::AutomationProperties::SetAutomationId(item, hstring{id});
    menu.Items().Append(item);
}

void addTool(MenuFlyout const& menu, InkTool tool) {
    const Tool* entry = findTool(tool);
    if (!entry) return;
    add(menu, ui::menuToggle(entry->icon, entry->title, app().ink().tool() == tool,
                             [tool] { app().ink().setTool(tool); }),
        std::wstring(entry->id) + L"Item");
}

}  // namespace

const Tool* findTool(InkTool tool) {
    const auto found = std::find_if(kTools.begin(), kTools.end(), [tool](const Tool& t) { return t.tool == tool; });
    return found == kTools.end() ? nullptr : &*found;
}

bool isShape(InkTool tool) {
    return tool == InkTool::Arrow || tool == InkTool::Line || tool == InkTool::Rectangle || tool == InkTool::Ellipse;
}

std::wstring colorName(std::uint32_t argb) {
    for (const Swatch& swatch : kSwatches)
        if (swatch.argb == argb) return swatch.name;
    return L"Свой цвет";
}

Media::SolidColorBrush colorBrush(std::uint32_t argb) {
    const auto part = [argb](int shift) { return static_cast<std::uint8_t>((argb >> shift) & 0xFF); };
    return Media::SolidColorBrush(winrt::Windows::UI::Color{part(24), part(16), part(8), part(0)});
}

void showBrushes(FrameworkElement const& anchor, HWND owner) {
    const auto menu = ui::makeMenu();
    addTool(menu, InkTool::Pen);
    addTool(menu, InkTool::Marker);
    open(menu, anchor, owner);
}

void showShapes(FrameworkElement const& anchor, HWND owner) {
    const auto menu = ui::makeMenu();
    for (const InkTool tool : {InkTool::Arrow, InkTool::Line, InkTool::Rectangle, InkTool::Ellipse})
        addTool(menu, tool);
    menu.Items().Append(ui::menuSeparator());
    const bool filled = app().settings().ink.fillShapes;
    add(menu, ui::menuToggle(Icon::Fill, L"Заливка фигур", filled, [filled] { app().ink().setFilled(!filled); }),
        L"InkFillItem");
    open(menu, anchor, owner);
}

void showColors(FrameworkElement const& anchor, HWND owner) {
    const auto menu = ui::makeMenu();
    const std::uint32_t current = app().ink().style().color;
    for (std::size_t i = 0; i < kSwatches.size(); ++i) {
        const Swatch& swatch = kSwatches[i];
        const auto item = ui::menuToggle(Icon::Color, swatch.name, swatch.argb == current,
                                         [argb = swatch.argb] { app().ink().setColor(argb); });
        item.Icon().Foreground(colorBrush(swatch.argb));
        add(menu, item, L"InkColor" + std::to_wstring(i));
    }
    open(menu, anchor, owner);
}

void showWidths(FrameworkElement const& anchor, HWND owner) {
    const auto menu = ui::makeMenu();
    const long current = std::lround(app().ink().style().width);
    const std::pair<int, const wchar_t*> widths[] = {{2, L"Тонкая, 2"}, {4, L"Средняя, 4"}, {8, L"Толстая, 8"}};
    for (const auto& [width, title] : widths) {
        add(menu, ui::menuToggle(Icon::StrokeWidth, title, current == width,
                                 [width = width] { app().ink().setWidth(width); }),
            L"InkWidth" + std::to_wstring(width));
    }
    open(menu, anchor, owner);
}

void showSizes(FrameworkElement const& anchor, HWND owner) {
    const auto menu = ui::makeMenu();
    const long current = std::lround(app().ink().style().fontSize);
    for (const int size : {16, 20, 28, 36, 48, 64}) {
        add(menu, ui::menuToggle(Icon::Text, L"Размер " + std::to_wstring(size), current == size,
                                 [size] { app().ink().setFontSize(size); }),
            L"InkSize" + std::to_wstring(size));
    }
    open(menu, anchor, owner);
}

}  // namespace sk::palette
