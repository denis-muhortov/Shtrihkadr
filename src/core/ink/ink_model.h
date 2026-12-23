#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "../geometry/geometry.h"

namespace sk {

enum class InkTool : std::uint8_t {
    Pen, Marker, Line, Arrow, Rectangle, Ellipse, Text, Select, Eraser, Cursor,
};

struct InkStyle {
    std::uint32_t color = 0xFFFFDF88;  // ARGB
    float width = 4;                   // физические пиксели источника (логические × масштаб)
    bool filled = false;
    float fontSize = 28;               // физические пиксели
    bool operator==(const InkStyle&) const = default;
};

// Объект разметки в координатах источника. Для Pen и Marker points — вся линия;
// для Line, Arrow, Rectangle, Ellipse — ровно две точки; для Text — одна (левый верхний угол).
struct InkShape {
    std::uint32_t id = 0;
    InkTool tool = InkTool::Pen;
    InkStyle style;
    std::vector<PointF> points;
    std::wstring text;
    SizeI textSize;  // измеренный размер подписи, заполняет отрисовщик
    bool operator==(const InkShape&) const = default;
};

RectF shapeBounds(const InkShape& shape);  // с учётом толщины и наконечника стрелки
bool hitShape(const InkShape& shape, PointF p, float tolerance);

// Наконечник стрелки: две точки «усов» для линии from → to.
struct ArrowHead { PointF left, right; };
ArrowHead arrowHead(PointF from, PointF to, float width);

// Shift: направление с шагом 45° для линии и стрелки, равные стороны для прямоугольника и эллипса.
PointF constrain(InkTool tool, PointF from, PointF to);

// Сглаживание штриха: точки ближе minStep отбрасываются, результат для кривых Безье.
struct BezierSegment { PointF c1, c2, end; };
std::vector<BezierSegment> smoothStroke(const std::vector<PointF>& points);

// Набор рисунков с отменой и повтором. Маски здесь не хранятся: очистка и отмена их не касаются.
// Не потокобезопасен; потоку записи передаётся неизменяемая копия через snapshot().
class InkDocument {
public:
    static constexpr std::size_t kHistoryLimit = 200;

    const std::vector<InkShape>& shapes() const { return shapes_; }
    const std::optional<InkShape>& live() const { return live_; }  // рисуется прямо сейчас
    std::uint64_t revision() const { return revision_; }           // растёт при любом видимом изменении

    // Рисование. begin → extend… → commit либо cancel (Esc).
    void begin(InkTool tool, const InkStyle& style, PointF at);
    void extend(PointF to, bool shift);
    bool commit();   // false, если объект пустой и не добавлен
    void cancel();

    std::uint32_t addText(const InkStyle& style, PointF at, std::wstring text);  // 0 для пустого текста
    bool setText(std::uint32_t id, std::wstring text);
    void setTextSize(std::uint32_t id, SizeI size);  // не создаёт шага отмены

    std::optional<std::uint32_t> hitTest(PointF p, float tolerance) const;  // верхний объект
    bool erase(std::uint32_t id);
    // Перенос и изменение размера: beginTransform фиксирует один шаг отмены на весь жест.
    bool beginTransform(std::uint32_t id);
    void moveBy(float dx, float dy);
    void resizeTo(const RectF& bounds);
    void endTransform();
    bool setStyle(std::uint32_t id, const InkStyle& style);

    void clear();  // отменяемая
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }
    bool undo();
    bool redo();

    // Все видимые объекты вместе с текущим штрихом.
    std::vector<InkShape> snapshot() const;

private:
    void remember();
    void rememberGesture();  // не более одного шага отмены на жест

    std::vector<InkShape> shapes_;
    std::optional<InkShape> live_;
    std::vector<std::vector<InkShape>> undo_, redo_;
    std::optional<std::uint32_t> transforming_;
    std::vector<InkShape> beforeTransform_;
    bool gestureRemembered_ = false;
    std::uint32_t nextId_ = 1;
    std::uint64_t revision_ = 0;
};

}  // namespace sk
