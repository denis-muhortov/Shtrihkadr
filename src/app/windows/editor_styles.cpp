#include "pch.h"
#include "editor_styles.h"

#include <algorithm>
#include <cmath>

namespace sk {
namespace {

float factor(InkTool tool) { return tool == InkTool::Marker ? 4.0f : 1.0f; }  // как у палитры видео

}  // namespace

std::size_t EditorStyles::index(InkTool tool) {
    const auto i = static_cast<std::size_t>(tool);
    return i < kInkToolCount ? i : 0;
}

void EditorStyles::load(const InkSettings& ink, float unit) {
    tools_ = {};
    for (std::size_t i = 0; i < std::min(ink.tools.size(), tools_.size()); ++i) tools_[i] = ink.tools[i];
    filled_ = ink.fillShapes;
    fontSize_ = ink.fontSize;
    unit_ = std::max(0.5f, unit);
}

InkStyle EditorStyles::style(InkTool tool) const {
    InkStyle style;
    style.color = color(tool);
    style.width = static_cast<float>(width(tool)) * unit_ * factor(tool);
    style.filled = filled_ && (tool == InkTool::Rectangle || tool == InkTool::Ellipse);
    style.fontSize = static_cast<float>(fontSize_) * unit_;
    return style;
}

int EditorStyles::widthOf(const InkShape& shape) const {
    return static_cast<int>(std::lround(shape.style.width / (unit_ * factor(shape.tool))));
}

int EditorStyles::fontSizeOf(const InkShape& shape) const {
    return static_cast<int>(std::lround(shape.style.fontSize / unit_));
}

InkStyle EditorStyles::withWidth(const InkShape& shape, int logical) const {
    InkStyle style = shape.style;
    style.width = static_cast<float>(logical) * unit_ * factor(shape.tool);
    return style;
}

InkStyle EditorStyles::withFontSize(const InkShape& shape, int logical) const {
    InkStyle style = shape.style;
    style.fontSize = static_cast<float>(logical) * unit_;
    return style;
}

}  // namespace sk
