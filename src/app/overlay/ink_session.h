#pragma once
// Реализация InkController. Состояние и команды — ink_controller.cpp, ввод и отрисовка — ink_events.cpp.
#include <memory>
#include <optional>
#include <tuple>

#include "ink_canvas.h"
#include "ink_controller.h"
#include "ink_cursor.h"
#include "ink_gesture.h"
#include "ink_input.h"
#include "ink_paint.h"

namespace sk {

class InkSession final : public InkController, private InkInputSink {
public:
    InkSession() = default;
    ~InkSession() override;

    void setTarget(const CaptureTarget& target) override;
    void setActive(bool active) override;
    bool active() const override { return active_; }
    void returnFocus() override;
    void hideAll() override;
    void restore() override;

    void setTool(InkTool tool) override;
    InkTool tool() const override { return tool_; }
    void setColor(std::uint32_t argb) override;
    void setWidth(int logical) override;
    void setFilled(bool filled) override;
    void setFontSize(int logical) override;
    InkStyle style() const override;  // толщина и кегль — логические, как в setWidth и setFontSize

    void undo() override;
    void redo() override;
    void clear() override;
    bool canUndo() const override { return document_.canUndo() || (edit_ && !edit_->text.empty()); }
    bool canRedo() const override { return document_.canRedo(); }
    bool empty() const override { return document_.shapes().empty() && !edit_; }

private:
    // ink_controller.cpp
    float scale() const;
    float reach() const { return 8 * scale(); }
    InkTool styleTool() const;                // инструмент, чьи настройки меняет палитра
    InkStyle toolStyle(InkTool tool) const;   // физические пиксели источника
    const InkShape* selection() const;        // выделенный объект при инструменте «Выделение»
    bool restyleSelection(const InkStyle& style);
    void refreshCanvas();
    void present(bool force = true);          // холст, снимок для ролика и состояние палитры
    void publish(bool force);
    void report();
    std::vector<InkShape> picture() const;    // документ вместе с набираемой подписью
    void measure(std::uint32_t id);
    void startText(PointF at);
    void editShape(const InkShape& shape);
    void finishText();
    void cancelText();
    void textChanged();
    void endCaret();

    // ink_events.cpp
    std::optional<LRESULT> message(UINT message, WPARAM wParam, LPARAM lParam);
    void paint(const OverlayFrame& frame);
    void tick();
    bool keyDown(WPARAM key);
    bool textKey(WPARAM key, bool control);
    void nudge(int dx, int dy);
    void passthrough(bool on);
    void requestExit();
    void focusCanvas();
    bool drawingWindow(HWND window) const;  // холст или палитра
    HCURSOR cursor();
    void pointerDown(PointF at, bool eraserEnd) override;
    void pointerMove(const std::vector<PointF>& path, bool shift) override;
    void pointerUp(PointF at, bool shift) override;
    void pointerLost() override;
    void pointerHover(PointF at) override { hover_ = at; }

    InkDocument document_;
    InkGesture gesture_{document_};
    std::optional<InkTextEdit> edit_;
    InkInput input_{*this};
    InkCursors cursors_;
    winrt::com_ptr<ID2D1DeviceContext5> context_;
    std::unique_ptr<InkRenderer> renderer_;
    CaptureTarget target_;
    InkTool tool_ = InkTool::Pen;
    InkTool lastDraw_ = InkTool::Pen;
    bool active_ = false;
    bool hidden_ = false;    // hideAll: до restore, включения рисования или нового источника
    bool space_ = false;     // пробел удерживается: мышь уходит в программу
    PointF hover_, down_;
    ULONGLONG downAt_ = 0;
    ULONGLONG hintUntil_ = 0;
    ULONGLONG publishedAt_ = 0;
    bool pending_ = false;   // есть изменения, не переданные рекордеру из-за частоты
    std::tuple<bool, bool, bool> reported_{false, false, true};
    HWND previous_ = nullptr;  // где была клавиатура до рисования
    std::unique_ptr<InkCanvas> canvas_;  // последним: разрушается первым
};

}  // namespace sk
