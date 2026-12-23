#include "pch.h"
#include "settings_ink.h"

#include <array>

#include "../model/app_controller.h"
#include "settings_colors.h"

namespace sk::prefs {
namespace {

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

}  // namespace

void buildInkSettings(Form& form) {
    form.heading(L"Цвета рисунков");
    form.note(L"У каждого инструмента свой цвет и своя толщина.");
    for (const Tool& entry : kTools) {
        const auto index = static_cast<std::size_t>(entry.tool);
        const std::wstring colorId = L"SettingsInk" + std::wstring(entry.id) + L"Color";
        const std::wstring colorTitle = std::wstring(entry.title) + L", цвет";
        colorPicker(form, {.title = colorTitle, .id = colorId, .icon = entry.icon},
                    [index] { return app().settings().ink.tools[index].color; },
                    [index](std::uint32_t color) {
                        app().updateSettings([index, color](Settings& s) { s.ink.tools[index].color = color; });
                    });
        if (entry.tool == InkTool::Text) continue;  // у подписи вместо толщины размер шрифта
        const std::wstring widthId = L"SettingsInk" + std::wstring(entry.id) + L"Width";
        const std::wstring widthTitle = std::wstring(entry.title) + L", толщина";
        form.combo({.title = widthTitle, .id = widthId, .icon = Icon::StrokeWidth},
                   {L"Тонкая, 2", L"Средняя, 4", L"Толстая, 8"},
                   [index] {
                       const int width = app().settings().ink.tools[index].width;
                       for (std::size_t i = 0; i < kWidths.size(); ++i)
                           if (kWidths[i] == width) return static_cast<int>(i);
                       return -1;
                   },
                   [index](int choice) {
                       app().updateSettings([index, choice](Settings& s) {
                           s.ink.tools[index].width = kWidths[static_cast<std::size_t>(choice)];
                       });
                   });
    }
    form.toggle({.title = L"Заливка фигур", .id = L"SettingsInkFill", .icon = Icon::Fill},
                [] { return app().settings().ink.fillShapes; },
                [](bool on) { app().updateSettings([on](Settings& s) { s.ink.fillShapes = on; }); });
    form.number({.title = L"Размер текста подписей", .id = L"SettingsInkFontSize", .icon = Icon::Text},
                {8, 96, 2}, [] { return app().settings().ink.fontSize; },
                [](int size) { app().updateSettings([size](Settings& s) { s.ink.fontSize = size; }); });
}

}  // namespace sk::prefs
