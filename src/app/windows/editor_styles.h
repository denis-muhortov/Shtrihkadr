#pragma once
// Цвет, толщина и размер текста для снимка. Начальные значения берутся из настроек рисования,
// изменения живут только в этом окне и разметку видео не трогают.
#include <array>

#include "../../core/ink/ink_model.h"
#include "../../core/settings/settings.h"

namespace sk {

class EditorStyles {
public:
    // unit — физических пикселей снимка в одном логическом.
    void load(const InkSettings& ink, float unit);
    InkStyle style(InkTool tool) const;
    // Те же значения в логических единицах: для меню и пометки выбранного.
    std::uint32_t color(InkTool tool) const { return tools_[index(tool)].color; }
    int width(InkTool tool) const { return tools_[index(tool)].width; }
    bool filled() const { return filled_; }
    int fontSize() const { return fontSize_; }
    int widthOf(const InkShape& shape) const;
    int fontSizeOf(const InkShape& shape) const;

    void setColor(InkTool tool, std::uint32_t argb) { tools_[index(tool)].color = argb; }
    void setWidth(InkTool tool, int logical) { tools_[index(tool)].width = logical; }
    void setFilled(bool on) { filled_ = on; }
    void setFontSize(int logical) { fontSize_ = logical; }

    // Изменённое свойство переносится на уже нарисованный объект, остальные остаются прежними.
    InkStyle withWidth(const InkShape& shape, int logical) const;
    InkStyle withFontSize(const InkShape& shape, int logical) const;

private:
    static std::size_t index(InkTool tool);

    std::array<InkSettings::Tool, kInkToolCount> tools_{};
    bool filled_ = false;
    int fontSize_ = 28;
    float unit_ = 1;
};

}  // namespace sk
