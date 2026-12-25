#include "pch.h"
#include "settings_ink.h"

#include <array>

#include "../model/app_controller.h"
#include "settings_colors.h"

namespace sk::prefs {
namespace {

namespace Automation = winrt::Microsoft::UI::Xaml::Automation;

struct Tool {
    InkTool tool;
    Icon icon;
    std::wstring_view title;
    std::wstring_view id;
};
constexpr std::array<Tool, kInkToolCount> kTools{{
    {InkTool::Pen, Icon::Pen, L"Карандаш", L"Pen"},
    {InkTool::Marker, Icon::Marker, L"Маркер", L"Marker"},
    {InkTool::Line, Icon::Line, L"Линия", L"Line"},
    {InkTool::Arrow, Icon::Arrow, L"Стрелка", L"Arrow"},
    {InkTool::Rectangle, Icon::Rectangle, L"Прямоугольник", L"Rectangle"},
    {InkTool::Ellipse, Icon::Ellipse, L"Эллипс", L"Ellipse"},
    {InkTool::Text, Icon::Text, L"Текст", L"Text"},
}};
constexpr std::array<int, 3> kWidths{2, 4, 8};
constexpr double kSecond = 140;  // одна ширина у толщины и размера шрифта: образцы цвета стоят столбиком

}  // namespace

// Одна строка на инструмент: цвет и толщина, у подписи вместо толщины размер шрифта.
void buildInkSettings(Form& form) {
    form.heading(L"Рисунки");
    for (const Tool& entry : kTools) {
        const auto index = static_cast<std::size_t>(entry.tool);
        const std::wstring prefix = L"SettingsInk" + std::wstring(entry.id);
        const bool text = entry.tool == InkTool::Text;
        auto pair = line(12);
        pair.Children().Append(colorButton(
            form, std::wstring(entry.title) + L", цвет", prefix + L"Color",
            [index] { return app().settings().ink.tools[index].color; },
            [index](std::uint32_t color) {
                app().updateSettings([index, color](Settings& s) { s.ink.tools[index].color = color; });
            },
            true));
        if (text) {
            auto size = form.spin({8, 96, 2}, [] { return app().settings().ink.fontSize; },
                                  [](int value) {
                                      app().updateSettings([value](Settings& s) { s.ink.fontSize = value; });
                                  });
            size.Width(kSecond);
            size.HorizontalAlignment(winrt::Microsoft::UI::Xaml::HorizontalAlignment::Left);
            Automation::AutomationProperties::SetName(size, L"Размер текста подписей");
            setId(size, L"SettingsInkFontSize");
            pair.Children().Append(size);
        } else {
            auto width = form.choice(
                {L"Тонкая", L"Средняя", L"Толстая"},
                [index] {
                    const int current = app().settings().ink.tools[index].width;
                    for (std::size_t i = 0; i < kWidths.size(); ++i)
                        if (kWidths[i] == current) return static_cast<int>(i);
                    return -1;
                },
                [index](int choice) {
                    app().updateSettings([index, choice](Settings& s) {
                        s.ink.tools[index].width = kWidths[static_cast<std::size_t>(choice)];
                    });
                });
            width.MinWidth(kSecond);
            const std::wstring title = std::wstring(entry.title) + L", толщина";
            Automation::AutomationProperties::SetName(width, winrt::hstring{title});
            setId(width, prefix + L"Width");
            pair.Children().Append(width);
        }
        form.row({.title = entry.title, .id = L"", .hint = text ? L"Цвет и размер шрифта" : L"", .icon = entry.icon},
                 pair);
    }
    form.toggle({.title = L"Заливка фигур", .id = L"SettingsInkFill", .icon = Icon::Fill},
                [] { return app().settings().ink.fillShapes; },
                [](bool on) { app().updateSettings([on](Settings& s) { s.ink.fillShapes = on; }); });
}

}  // namespace sk::prefs
