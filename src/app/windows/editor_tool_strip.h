#pragma once
// Ряд инструментов снимка: те же, что в палитре, обрезка, маски, отмена, повтор и очистка рисунков.
#include <functional>
#include <memory>
#include <vector>

#include "editor_controls.h"
#include "editor_gesture.h"

namespace sk {

struct StripActions {
    std::function<void(EditorTool)> pick;
    std::function<void()> undo, redo, clear;
    winrt::Microsoft::UI::Xaml::Controls::Control canvas{nullptr};  // сюда уходит фокус с выключаемой кнопки
};

class ToolStrip : public std::enable_shared_from_this<ToolStrip> {
public:
    static std::shared_ptr<ToolStrip> create(winrt::Microsoft::UI::Xaml::Controls::StackPanel const& host,
                                             StripActions actions);
    void show(EditorTool current, bool canUndo, bool canRedo, bool canClear, bool enabled);

private:
    explicit ToolStrip(StripActions actions) : actions_(std::move(actions)) {}
    void build(winrt::Microsoft::UI::Xaml::Controls::StackPanel const& host);

    struct Entry {
        EditorTool tool;
        winrt::Microsoft::UI::Xaml::Controls::Primitives::ToggleButton button{nullptr};
    };
    StripActions actions_;
    std::vector<Entry> tools_;
    winrt::Microsoft::UI::Xaml::Controls::Button undo_{nullptr}, redo_{nullptr}, clear_{nullptr};
};

const wchar_t* editorToolName(EditorTool tool);

}  // namespace sk
