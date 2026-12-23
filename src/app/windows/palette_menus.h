#pragma once
// Меню палитры: кисти, фигуры, цвета, толщина и размер подписи.
#include <array>
#include <cstdint>
#include <string>

#include "../../core/ink/ink_model.h"
#include "../../core/ui/icons.h"

namespace sk::palette {

struct Tool {
    InkTool tool;
    Icon icon;
    std::wstring_view title;
    std::wstring_view id;
};
inline constexpr std::array<Tool, 9> kTools{{
    {InkTool::Pen, Icon::Pen, L"Карандаш", L"InkPen"},
    {InkTool::Marker, Icon::Marker, L"Маркер", L"InkMarker"},
    {InkTool::Arrow, Icon::Arrow, L"Стрелка", L"InkArrow"},
    {InkTool::Line, Icon::Line, L"Линия", L"InkLine"},
    {InkTool::Rectangle, Icon::Rectangle, L"Прямоугольник", L"InkRectangle"},
    {InkTool::Ellipse, Icon::Ellipse, L"Эллипс", L"InkEllipse"},
    {InkTool::Text, Icon::Text, L"Текст", L"InkText"},
    {InkTool::Select, Icon::Select, L"Выделить объект", L"InkSelect"},
    {InkTool::Eraser, Icon::Eraser, L"Ластик", L"InkEraser"},
}};

const Tool* findTool(InkTool tool);
bool isShape(InkTool tool);
std::wstring colorName(std::uint32_t argb);
winrt::Microsoft::UI::Xaml::Media::SolidColorBrush colorBrush(std::uint32_t argb);

// Меню раскрывается у anchor; после закрытия клавиатура возвращается туда, где была.
void showBrushes(winrt::Microsoft::UI::Xaml::FrameworkElement const& anchor, HWND owner);
void showShapes(winrt::Microsoft::UI::Xaml::FrameworkElement const& anchor, HWND owner);
void showColors(winrt::Microsoft::UI::Xaml::FrameworkElement const& anchor, HWND owner);
void showWidths(winrt::Microsoft::UI::Xaml::FrameworkElement const& anchor, HWND owner);
void showSizes(winrt::Microsoft::UI::Xaml::FrameworkElement const& anchor, HWND owner);

}  // namespace sk::palette
