#include "../../engine/platform/win.h"

#include "ink_session.h"

#include <algorithm>
#include <cmath>

#include "../model/app_controller.h"

namespace sk {
namespace {

constexpr ULONGLONG kHintMs = 2000;
constexpr ULONGLONG kPublishMs = 16;
constexpr float kMarkerFactor = 4;  // маркер заметно шире карандаша той же толщины

float widthFactor(InkTool tool) { return tool == InkTool::Marker ? kMarkerFactor : 1.0f; }
bool hasFill(InkTool tool) { return tool == InkTool::Rectangle || tool == InkTool::Ellipse; }
bool hasStyle(InkTool tool) { return static_cast<std::size_t>(tool) < kInkToolCount; }

}  // namespace

std::unique_ptr<InkController> InkController::create() { return std::make_unique<InkSession>(); }

InkSession::~InkSession() {
    input_.reset();
    canvas_.reset();
}

float InkSession::scale() const {
    if (canvas_) return canvas_->scale();
    const TargetState state = inspectTarget(target_);
    return state.status == TargetStatus::Ready ? static_cast<float>(state.geometry.dpi) / 96.0f : 1.0f;
}

InkTool InkSession::styleTool() const { return hasStyle(tool_) ? tool_ : lastDraw_; }

InkStyle InkSession::toolStyle(InkTool tool) const {
    const InkSettings& ink = app().settings().ink;
    const auto index = static_cast<std::size_t>(hasStyle(tool) ? tool : lastDraw_);
    InkStyle style;
    int width = 4;
    if (index < ink.tools.size()) {
        style.color = ink.tools[index].color;
        width = ink.tools[index].width;
    }
    const float unit = scale();
    style.width = static_cast<float>(width) * unit * widthFactor(tool);
    style.filled = ink.fillShapes && hasFill(tool);
    style.fontSize = static_cast<float>(ink.fontSize) * unit;
    return style;
}

const InkShape* InkSession::selection() const {
    return tool_ == InkTool::Select ? gesture_.selectedShape() : nullptr;
}

InkStyle InkSession::style() const {
    const InkShape* selected = selection();
    const InkTool tool = edit_ ? InkTool::Text : selected ? selected->tool : styleTool();
    InkStyle style = edit_ ? edit_->style : selected ? selected->style : toolStyle(tool);
    const float unit = std::max(0.1f, scale());
    style.width = std::round(style.width / (unit * widthFactor(tool)));
    style.fontSize = std::round(style.fontSize / unit);
    return style;
}

bool InkSession::restyleSelection(const InkStyle& style) {
    const InkShape* selected = selection();
    if (!selected) return false;
    const std::uint32_t id = selected->id;
    document_.setStyle(id, style);
    measure(id);
    return true;
}

void InkSession::setColor(std::uint32_t argb) {
    const InkShape* selected = edit_ ? nullptr : selection();
    if (selected) {
        InkStyle style = selected->style;
        style.color = argb;
        restyleSelection(style);
    } else {
        if (edit_) edit_->style.color = argb;
        const auto index = static_cast<std::size_t>(edit_ ? InkTool::Text : styleTool());
        app().updateSettings([index, argb](Settings& s) {
            if (index < s.ink.tools.size()) s.ink.tools[index].color = argb;
        });
    }
    present();
    if (changed) changed();
}

void InkSession::setWidth(int logical) {
    if (const InkShape* selected = selection(); selected && !edit_) {
        InkStyle style = selected->style;
        style.width = static_cast<float>(logical) * scale() * widthFactor(selected->tool);
        restyleSelection(style);
    } else {
        const auto index = static_cast<std::size_t>(styleTool());
        app().updateSettings([index, logical](Settings& s) {
            if (index < s.ink.tools.size()) s.ink.tools[index].width = logical;
        });
    }
    present();
    if (changed) changed();
}

void InkSession::setFilled(bool filled) {
    if (const InkShape* selected = selection(); selected && hasFill(selected->tool)) {
        InkStyle style = selected->style;
        style.filled = filled;
        restyleSelection(style);
    } else {
        app().updateSettings([filled](Settings& s) { s.ink.fillShapes = filled; });
    }
    present();
    if (changed) changed();
}

void InkSession::setFontSize(int logical) {
    const InkShape* selected = edit_ ? nullptr : selection();
    if (selected && selected->tool == InkTool::Text) {
        InkStyle style = selected->style;
        style.fontSize = static_cast<float>(logical) * scale();
        restyleSelection(style);
    } else {
        app().updateSettings([logical](Settings& s) { s.ink.fontSize = logical; });
        if (edit_) {
            edit_->style.fontSize = static_cast<float>(logical) * scale();
            textChanged();
        }
    }
    present();
    if (changed) changed();
}

void InkSession::setTool(InkTool tool) {
    if (tool == InkTool::Cursor) {
        requestExit();
        return;
    }
    finishText();
    gesture_.release();
    tool_ = tool;
    if (hasStyle(tool)) lastDraw_ = tool;
    if (tool != InkTool::Select) gesture_.select(0);
    present();
    if (changed) changed();
}

void InkSession::setTarget(const CaptureTarget& target) {
    hidden_ = false;
    if (!(target == target_)) {
        input_.reset();
        endCaret();
        edit_.reset();
        gesture_.reset();
        document_ = InkDocument{};
        target_ = target;
        if (canvas_) canvas_->setTarget(target_);
    }
    present();
}

void InkSession::setActive(bool active) {
    if (active == active_ && !(active && hidden_)) return;
    space_ = false;
    if (active) {
        active_ = true;
        hidden_ = false;
        hintUntil_ = ::GetTickCount64() + kHintMs;
        refreshCanvas();
        if (canvas_) {
            canvas_->setPassthrough(false);
            if (const HWND front = ::GetForegroundWindow(); front && !drawingWindow(front)) previous_ = front;
            canvas_->takeFocus();
        }
    } else {
        finishText();
        input_.reset();
        gesture_.release();
        gesture_.select(0);
        active_ = false;
        hintUntil_ = 0;
    }
    present();
    if (changed) changed();
}

void InkSession::hideAll() {
    finishText();
    input_.reset();
    gesture_.release();
    space_ = false;
    hidden_ = true;
    present();
}

void InkSession::restore() {
    if (!std::exchange(hidden_, false)) return;
    present();
}

void InkSession::undo() {
    finishText();
    gesture_.release();
    document_.undo();
    gesture_.validate();
    present();
}

void InkSession::redo() {
    finishText();
    gesture_.release();
    document_.redo();
    gesture_.validate();
    present();
}

void InkSession::clear() {
    cancelText();
    gesture_.release();
    document_.clear();
    gesture_.select(0);
    present();
}

void InkSession::refreshCanvas() {
    const bool wanted = !hidden_ && target_.kind != TargetKind::None &&
                        (active_ || edit_ || document_.live() || !document_.shapes().empty());
    if (!canvas_) {
        if (!wanted) return;
        canvas_ = InkCanvas::create({[this](UINT m, WPARAM w, LPARAM l) { return message(m, w, l); },
                                     [this](const OverlayFrame& frame) { paint(frame); }, [this] { tick(); }});
        if (!canvas_) return;
        canvas_->setTarget(target_);
    }
    canvas_->update(wanted, active_);
}

void InkSession::present(bool force) {
    refreshCanvas();
    if (canvas_) canvas_->invalidate();
    publish(force);
    report();
}

std::vector<InkShape> InkSession::picture() const {
    std::vector<InkShape> shapes = document_.snapshot();
    if (!edit_) return shapes;
    const bool blank = edit_->text.find_first_not_of(L" \n") == std::wstring::npos;
    const auto found = edit_->id == 0 ? shapes.end()
                                      : std::find_if(shapes.begin(), shapes.end(),
                                                     [this](const InkShape& s) { return s.id == edit_->id; });
    if (found != shapes.end() && blank) {
        shapes.erase(found);
    } else if (!blank) {
        InkShape typed = edit_->shape(measureInkText(edit_->text, edit_->style.fontSize));
        if (found != shapes.end()) *found = std::move(typed);
        else shapes.push_back(std::move(typed));
    }
    return shapes;
}

void InkSession::publish(bool force) {
    if (!published) return;
    const ULONGLONG now = ::GetTickCount64();
    if (!force && now - publishedAt_ < kPublishMs) {
        pending_ = true;
        return;
    }
    pending_ = false;
    publishedAt_ = now;
    published(std::make_shared<const std::vector<InkShape>>(picture()));
}

void InkSession::report() {
    const std::tuple<bool, bool, bool> now{canUndo(), canRedo(), empty()};
    if (now == reported_) return;
    reported_ = now;
    if (changed) changed();
}

void InkSession::measure(std::uint32_t id) {
    const auto& shapes = document_.shapes();
    const auto found = std::find_if(shapes.begin(), shapes.end(), [id](const InkShape& s) { return s.id == id; });
    if (found == shapes.end() || found->tool != InkTool::Text) return;
    document_.setTextSize(id, measureInkText(found->text, found->style.fontSize));
}

void InkSession::startText(PointF at) {
    if (const auto hit = document_.hitTest(at, reach())) {
        const auto& shapes = document_.shapes();
        const auto found =
            std::find_if(shapes.begin(), shapes.end(), [&hit](const InkShape& s) { return s.id == *hit; });
        if (found != shapes.end() && found->tool == InkTool::Text) {
            editShape(*found);
            return;
        }
    }
    InkTextEdit edit;
    edit.style = toolStyle(InkTool::Text);
    edit.at = {at.x, at.y - edit.style.fontSize * 0.66f};  // щелчок приходится на середину строки
    edit_ = std::move(edit);
    if (canvas_) ::CreateCaret(canvas_->hwnd(), nullptr, 1, static_cast<int>(edit_->style.fontSize));
    textChanged();
}

void InkSession::editShape(const InkShape& shape) {
    if (shape.points.empty()) return;
    edit_ = InkTextEdit{shape.id, shape.points.front(), shape.style, shape.text, shape.text.size()};
    gesture_.select(0);
    if (canvas_) ::CreateCaret(canvas_->hwnd(), nullptr, 1, static_cast<int>(shape.style.fontSize));
    textChanged();
}

// Системная каретка не видна: по ней окно набора IME и лупа находят место ввода.
void InkSession::textChanged() {
    if (!edit_) return;
    const RectF caret = inkCaret(*edit_);
    ::SetCaretPos(static_cast<int>(caret.x), static_cast<int>(caret.y));
    present();
}

void InkSession::endCaret() {
    if (edit_) ::DestroyCaret();
}

void InkSession::finishText() {
    if (!edit_) return;
    endCaret();
    const InkTextEdit edit = std::move(*edit_);
    edit_.reset();
    std::uint32_t id = edit.id;
    if (id == 0) {
        id = document_.addText(edit.style, edit.at, edit.text);
    } else {
        document_.setText(id, edit.text);  // стёртая целиком подпись удаляется
        document_.setStyle(id, edit.style);
    }
    measure(id);
    present();
}

void InkSession::cancelText() {
    if (!edit_) return;
    endCaret();
    edit_.reset();
    present();
}

}  // namespace sk
