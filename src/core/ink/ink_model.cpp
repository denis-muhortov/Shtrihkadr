#include "ink_model.h"

#include <algorithm>
#include <cmath>
#include <cwctype>

namespace sk {
namespace {

bool isStroke(InkTool tool) { return tool == InkTool::Pen || tool == InkTool::Marker; }
bool isDrawing(InkTool tool) {
    return isStroke(tool) || tool == InkTool::Line || tool == InkTool::Arrow || tool == InkTool::Rectangle ||
           tool == InkTool::Ellipse;
}
bool isEmptyShape(const InkShape& s) {
    if (isStroke(s.tool)) return s.points.empty();
    const float dx = std::fabs(s.points[1].x - s.points[0].x), dy = std::fabs(s.points[1].y - s.points[0].y);
    if (s.tool == InkTool::Rectangle || s.tool == InkTool::Ellipse) return dx < 1.0f || dy < 1.0f;
    return dx < 1.0f && dy < 1.0f;
}
bool isBlank(const std::wstring& text) {
    return std::all_of(text.begin(), text.end(), [](wchar_t c) { return std::iswspace(static_cast<std::wint_t>(c)) != 0; });
}

std::vector<InkShape>::iterator findShape(std::vector<InkShape>& shapes, std::uint32_t id) {
    return std::find_if(shapes.begin(), shapes.end(), [id](const InkShape& s) { return s.id == id; });
}

}  // namespace

void InkDocument::remember() {
    undo_.push_back(shapes_);
    if (undo_.size() > kHistoryLimit) undo_.erase(undo_.begin());
    redo_.clear();
}

void InkDocument::rememberGesture() {
    if (gestureRemembered_) return;
    gestureRemembered_ = true;
    remember();
}

void InkDocument::begin(InkTool tool, const InkStyle& style, PointF at) {
    if (!isDrawing(tool)) return;
    endTransform();
    commit();  // потерянное отпускание кнопки не должно стирать предыдущий штрих
    InkShape shape;
    shape.tool = tool;
    shape.style = style;
    shape.points = isStroke(tool) ? std::vector<PointF>{at} : std::vector<PointF>{at, at};
    live_ = std::move(shape);
    ++revision_;
}

void InkDocument::extend(PointF to, bool shift) {
    if (!live_) return;
    if (isStroke(live_->tool)) {
        if (live_->points.back() == to) return;
        live_->points.push_back(to);
    } else {
        const PointF end = shift ? constrain(live_->tool, live_->points[0], to) : to;
        if (live_->points[1] == end) return;
        live_->points[1] = end;
    }
    ++revision_;
}

bool InkDocument::commit() {
    if (!live_) return false;
    InkShape shape = std::move(*live_);
    live_.reset();
    ++revision_;
    if (isEmptyShape(shape)) return false;
    remember();
    shape.id = nextId_++;
    shapes_.push_back(std::move(shape));
    return true;
}

void InkDocument::cancel() {
    if (!live_) return;
    live_.reset();
    ++revision_;
}

std::uint32_t InkDocument::addText(const InkStyle& style, PointF at, std::wstring text) {
    if (isBlank(text)) return 0;
    endTransform();
    remember();
    InkShape shape;
    shape.id = nextId_++;
    shape.tool = InkTool::Text;
    shape.style = style;
    shape.points = {at};
    shape.text = std::move(text);
    shapes_.push_back(std::move(shape));
    ++revision_;
    return shapes_.back().id;
}

bool InkDocument::setText(std::uint32_t id, std::wstring text) {
    endTransform();
    const auto it = findShape(shapes_, id);
    if (it == shapes_.end() || it->tool != InkTool::Text) return false;
    if (it->text == text) return true;
    // Стёртый целиком текст убирает объект: невидимая подпись никому не нужна.
    if (isBlank(text)) return erase(id);
    remember();  // копирует shapes_, итератор остаётся действительным
    it->text = std::move(text);
    it->textSize = {};
    ++revision_;
    return true;
}

void InkDocument::setTextSize(std::uint32_t id, SizeI size) {
    const auto it = findShape(shapes_, id);
    if (it == shapes_.end()) return;
    const std::wstring text = it->text;
    const float fontSize = it->style.fontSize;
    it->textSize = size;
    // Измерение приходит после записи в историю, поэтому дописывается и в сохранённые копии.
    for (auto* history : {&undo_, &redo_}) {
        for (auto& shapes : *history) {
            const auto old = findShape(shapes, id);
            if (old != shapes.end() && old->text == text && old->style.fontSize == fontSize) old->textSize = size;
        }
    }
}

std::optional<std::uint32_t> InkDocument::hitTest(PointF p, float tolerance) const {
    for (auto it = shapes_.rbegin(); it != shapes_.rend(); ++it) {
        if (hitShape(*it, p, tolerance)) return it->id;
    }
    return std::nullopt;
}

bool InkDocument::erase(std::uint32_t id) {
    endTransform();
    const auto it = findShape(shapes_, id);
    if (it == shapes_.end()) return false;
    remember();
    shapes_.erase(it);
    ++revision_;
    return true;
}

bool InkDocument::beginTransform(std::uint32_t id) {
    endTransform();
    if (findShape(shapes_, id) == shapes_.end()) return false;
    transforming_ = id;
    beforeTransform_ = shapes_;
    gestureRemembered_ = false;
    return true;
}

void InkDocument::moveBy(float dx, float dy) {
    if (!transforming_ || (dx == 0.0f && dy == 0.0f)) return;
    const auto it = findShape(shapes_, *transforming_);
    if (it == shapes_.end()) return;
    // Шаг отмены появляется при первом настоящем изменении: щелчок без движения историю не трогает.
    rememberGesture();
    for (PointF& p : it->points) {
        p.x += dx;
        p.y += dy;
    }
    ++revision_;
}

void InkDocument::resizeTo(const RectF& bounds) {
    if (!transforming_) return;
    const auto original = findShape(beforeTransform_, *transforming_);
    const auto it = findShape(shapes_, *transforming_);
    if (original == beforeTransform_.end() || it == shapes_.end() || original->points.empty()) return;

    // Пересчёт всегда от исходной формы: схлопнутую рамку можно растянуть обратно.
    float left = original->points[0].x, top = original->points[0].y, right = left, bottom = top;
    for (const PointF& p : original->points) {
        left = std::min(left, p.x);
        top = std::min(top, p.y);
        right = std::max(right, p.x);
        bottom = std::max(bottom, p.y);
    }
    const RectF visual = shapeBounds(*original);
    const float x = std::min(bounds.x, bounds.right()), y = std::min(bounds.y, bounds.bottom());
    const float w = std::fabs(bounds.w), h = std::fabs(bounds.h);
    InkShape resized = *original;

    if (resized.tool == InkTool::Text) {
        const float scale = visual.h > 0 ? std::max(h, 1.0f) / visual.h : 1.0f;
        resized.style.fontSize = std::max(1.0f, original->style.fontSize * scale);
        resized.textSize = {static_cast<int>(std::lround(static_cast<float>(original->textSize.w) * scale)),
                            static_cast<int>(std::lround(static_cast<float>(original->textSize.h) * scale))};
        resized.points[0] = {x, y};
    } else {
        // bounds — видимые границы (как у shapeBounds), точки лежат внутри на прежних отступах.
        const float insetL = left - visual.x, insetT = top - visual.y;
        const float insetR = visual.right() - right, insetB = visual.bottom() - bottom;
        const float newW = std::max(0.0f, w - insetL - insetR), newH = std::max(0.0f, h - insetT - insetB);
        const float newX = newW > 0 ? x + insetL : x + w / 2, newY = newH > 0 ? y + insetT : y + h / 2;
        const float oldW = right - left, oldH = bottom - top;
        for (PointF& p : resized.points) {
            p.x = oldW > 0 ? newX + (p.x - left) * (newW / oldW) : x + w / 2;
            p.y = oldH > 0 ? newY + (p.y - top) * (newH / oldH) : y + h / 2;
        }
    }
    if (resized == *it) return;
    rememberGesture();
    *it = std::move(resized);
    ++revision_;
}

void InkDocument::endTransform() {
    transforming_.reset();
    beforeTransform_.clear();
}

bool InkDocument::setStyle(std::uint32_t id, const InkStyle& style) {
    endTransform();
    const auto it = findShape(shapes_, id);
    if (it == shapes_.end()) return false;
    if (it->style == style) return true;
    remember();
    if (it->style.fontSize != style.fontSize) it->textSize = {};
    it->style = style;
    ++revision_;
    return true;
}

void InkDocument::clear() {
    endTransform();
    cancel();
    if (shapes_.empty()) return;
    remember();
    shapes_.clear();
    ++revision_;
}

bool InkDocument::undo() {
    endTransform();
    if (undo_.empty()) return false;
    redo_.push_back(std::move(shapes_));
    shapes_ = std::move(undo_.back());
    undo_.pop_back();
    ++revision_;
    return true;
}

bool InkDocument::redo() {
    endTransform();
    if (redo_.empty()) return false;
    undo_.push_back(std::move(shapes_));
    shapes_ = std::move(redo_.back());
    redo_.pop_back();
    ++revision_;
    return true;
}

std::vector<InkShape> InkDocument::snapshot() const {
    std::vector<InkShape> all = shapes_;
    if (live_) all.push_back(*live_);
    return all;
}

}  // namespace sk
