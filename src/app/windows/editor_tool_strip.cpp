#include "pch.h"
#include "editor_tool_strip.h"

namespace sk {
namespace {

namespace muxc = winrt::Microsoft::UI::Xaml::Controls;

struct ToolInfo {
    EditorTool tool;
    Icon icon;
    const wchar_t* name;
    const wchar_t* id;
};
constexpr ToolInfo kTools[] = {
    {EditorTool::Pen, Icon::Pen, L"Карандаш", L"ShotPen"},
    {EditorTool::Marker, Icon::Marker, L"Маркер", L"ShotMarker"},
    {EditorTool::Line, Icon::Line, L"Линия", L"ShotLine"},
    {EditorTool::Arrow, Icon::Arrow, L"Стрелка", L"ShotArrow"},
    {EditorTool::Rectangle, Icon::Rectangle, L"Прямоугольник", L"ShotRectangle"},
    {EditorTool::Ellipse, Icon::Ellipse, L"Эллипс", L"ShotEllipse"},
    {EditorTool::Text, Icon::Text, L"Текст", L"ShotText"},
    {EditorTool::Select, Icon::Select, L"Выделить объект", L"ShotSelect"},
    {EditorTool::Eraser, Icon::Eraser, L"Ластик", L"ShotEraser"},
    {EditorTool::Crop, Icon::Crop, L"Обрезать", L"ShotCrop"},
    {EditorTool::Plate, Icon::Mask, L"Непрозрачная плашка", L"ShotPlate"},
    {EditorTool::Blur, Icon::Blur, L"Размытие. Детали могут остаться различимыми", L"ShotBlur"},
    {EditorTool::Pixelate, Icon::Pixelate, L"Мозаика. Детали могут остаться различимыми", L"ShotPixelate"},
};

}  // namespace

const wchar_t* editorToolName(EditorTool tool) {
    if (tool == EditorTool::Blur) return L"Размытие";
    if (tool == EditorTool::Pixelate) return L"Мозаика";
    for (const ToolInfo& info : kTools)
        if (info.tool == tool) return info.name;
    return L"";
}

std::shared_ptr<ToolStrip> ToolStrip::create(muxc::StackPanel const& host, StripActions actions) {
    auto strip = std::shared_ptr<ToolStrip>(new ToolStrip(std::move(actions)));
    strip->build(host);
    return strip;
}

void ToolStrip::build(muxc::StackPanel const& host) {
    const auto weak = weak_from_this();
    for (const ToolInfo& info : kTools) {
        if (info.tool == EditorTool::Crop || info.tool == EditorTool::Plate) host.Children().Append(editorDivider());
        auto button = editorToggle(info.icon, info.name, info.id, [weak, tool = info.tool] {
            const auto self = weak.lock();
            if (self && self->actions_.pick) self->actions_.pick(tool);
        });
        host.Children().Append(button);
        tools_.push_back({info.tool, button});
    }
    host.Children().Append(editorDivider());
    const auto action = [weak](std::function<void()> StripActions::* member) {
        return [weak, member] {
            const auto self = weak.lock();
            if (self && self->actions_.*member) (self->actions_.*member)();
        };
    };
    undo_ = editorButton(Icon::Undo, L"Отменить", L"ShotUndo", L"Ctrl+Z", action(&StripActions::undo));
    redo_ = editorButton(Icon::Redo, L"Повторить", L"ShotRedo", L"Ctrl+Y", action(&StripActions::redo));
    clear_ = editorButton(Icon::Clear, L"Очистить рисунки", L"ShotClear", L"", action(&StripActions::clear));
    for (const auto& button : {undo_, redo_, clear_}) host.Children().Append(button);
}

void ToolStrip::show(EditorTool current, bool canUndo, bool canRedo, bool canClear, bool enabled) {
    for (const Entry& entry : tools_) {
        entry.button.IsChecked(entry.tool == current);
        entry.button.IsEnabled(enabled);
    }
    yieldFocus(undo_, enabled && canUndo, actions_.canvas);
    yieldFocus(redo_, enabled && canRedo, actions_.canvas);
    yieldFocus(clear_, enabled && canClear, actions_.canvas);
    undo_.IsEnabled(enabled && canUndo);
    redo_.IsEnabled(enabled && canRedo);
    clear_.IsEnabled(enabled && canClear);
}

}  // namespace sk
