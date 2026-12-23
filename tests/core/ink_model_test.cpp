#include "../check.h"

#include <cmath>

#include "../../src/core/ink/ink_model.h"

using namespace sk;

namespace {
const InkStyle kStyle{0xFFFF0000, 4.0f, false, 28.0f};

void draw(InkDocument& doc, InkTool tool, PointF from, PointF to, bool shift = false) {
    doc.begin(tool, kStyle, from);
    doc.extend(to, shift);
    doc.commit();
}
InkShape shapeOf(InkTool tool, std::vector<PointF> points) {
    InkShape s;
    s.tool = tool;
    s.style = kStyle;
    s.points = std::move(points);
    return s;
}
}  // namespace

TEST(ink_begin_extend_commit) {
    InkDocument doc;
    const auto start = doc.revision();
    doc.begin(InkTool::Pen, kStyle, {1, 1});
    CHECK(doc.live().has_value());
    CHECK_EQ(doc.snapshot().size(), 1u);
    CHECK(doc.shapes().empty());
    doc.extend({5, 5}, false);
    doc.extend({9, 5}, false);
    CHECK(doc.revision() > start);
    CHECK(doc.commit());
    CHECK(!doc.live());
    REQUIRE(doc.shapes().size() == 1);
    CHECK_EQ(doc.shapes()[0].points.size(), 3u);
    CHECK(doc.shapes()[0].id != 0);
    CHECK(!doc.commit());
}

TEST(ink_click_gives_dot_but_no_empty_figures) {
    InkDocument doc;
    doc.begin(InkTool::Pen, kStyle, {10, 10});
    CHECK(doc.commit());
    CHECK_EQ(doc.shapes().size(), 1u);
    CHECK_EQ(doc.shapes()[0].points.size(), 1u);
    for (const auto tool : {InkTool::Line, InkTool::Arrow, InkTool::Rectangle, InkTool::Ellipse}) {
        doc.begin(tool, kStyle, {10, 10});
        CHECK(!doc.commit());
    }
    draw(doc, InkTool::Rectangle, {10, 10}, {10, 90});
    CHECK_EQ(doc.shapes().size(), 1u);
    CHECK(doc.undo());
    CHECK(doc.shapes().empty());
    CHECK(!doc.canUndo());
}

TEST(ink_cancel_and_service_tools) {
    InkDocument doc;
    doc.begin(InkTool::Line, kStyle, {0, 0});
    doc.extend({50, 50}, false);
    const auto before = doc.revision();
    doc.cancel();
    CHECK(!doc.live());
    CHECK(doc.shapes().empty());
    CHECK(doc.revision() > before);
    for (const auto tool : {InkTool::Select, InkTool::Eraser, InkTool::Cursor, InkTool::Text}) {
        doc.begin(tool, kStyle, {0, 0});
        CHECK(!doc.live());
    }
    CHECK(!doc.canUndo());
}

TEST(ink_shift_constrains_direction_and_sides) {
    const PointF line = constrain(InkTool::Line, {0, 0}, {100, 10});
    CHECK_EQ(line.y, 0.0f);
    CHECK_NEAR(line.x, std::hypot(100.0f, 10.0f), 1e-3);
    const PointF diagonal = constrain(InkTool::Arrow, {10, 10}, {-70, 100});
    CHECK_NEAR(diagonal.x - 10, -(diagonal.y - 10), 1e-3);
    const PointF up = constrain(InkTool::Line, {5, 5}, {8, -90});
    CHECK_EQ(up.x, 5.0f);
    CHECK(constrain(InkTool::Rectangle, {10, 10}, {60, -10}) == (PointF{60, -40}));
    CHECK(constrain(InkTool::Ellipse, {0, 0}, {-3, 7}) == (PointF{-7, 7}));
    CHECK(constrain(InkTool::Pen, {0, 0}, {3, 7}) == (PointF{3, 7}));
    InkDocument doc;
    draw(doc, InkTool::Rectangle, {0, 0}, {40, 10}, true);
    CHECK(doc.shapes()[0].points[1] == (PointF{40, 40}));
}

TEST(ink_undo_redo_and_new_branch) {
    InkDocument doc;
    CHECK(!doc.undo());
    CHECK(!doc.redo());
    draw(doc, InkTool::Line, {0, 0}, {10, 0});
    draw(doc, InkTool::Line, {0, 5}, {10, 5});
    CHECK(doc.undo());
    CHECK_EQ(doc.shapes().size(), 1u);
    CHECK(doc.canRedo());
    CHECK(doc.redo());
    CHECK_EQ(doc.shapes().size(), 2u);
    doc.undo();
    draw(doc, InkTool::Line, {0, 9}, {10, 9});
    CHECK(!doc.canRedo());
}

TEST(ink_erase_and_clear_are_undoable) {
    InkDocument doc;
    doc.clear();
    CHECK(!doc.canUndo());
    draw(doc, InkTool::Line, {0, 0}, {100, 0});
    draw(doc, InkTool::Line, {0, 50}, {100, 50});
    const auto id = doc.hitTest({50, 1}, 2);
    REQUIRE(id.has_value());
    CHECK(!doc.hitTest({50, 25}, 2));
    CHECK(doc.erase(*id));
    CHECK(!doc.erase(*id));
    CHECK_EQ(doc.shapes().size(), 1u);
    doc.undo();
    CHECK_EQ(doc.shapes().size(), 2u);
    doc.clear();
    CHECK(doc.shapes().empty());
    CHECK(doc.undo());
    CHECK_EQ(doc.shapes().size(), 2u);
}

TEST(ink_move_is_one_undo_step) {
    InkDocument doc;
    draw(doc, InkTool::Rectangle, {10, 10}, {50, 30});
    const InkShape original = doc.shapes()[0];
    CHECK(!doc.beginTransform(999));
    REQUIRE(doc.beginTransform(original.id));
    for (int i = 0; i < 10; ++i) doc.moveBy(1, 2);
    doc.endTransform();
    CHECK(doc.shapes()[0].points[0] == (PointF{20, 30}));
    CHECK(doc.undo());
    CHECK(doc.shapes()[0] == original);
    CHECK(doc.redo());
    CHECK(doc.shapes()[0].points[1] == (PointF{60, 50}));
}

TEST(ink_gesture_returning_to_start_is_still_one_step) {
    InkDocument doc;
    draw(doc, InkTool::Line, {0, 0}, {10, 0});
    doc.beginTransform(doc.shapes()[0].id);
    for (const float dx : {3.0f, -3.0f, 7.0f}) doc.moveBy(dx, 0);
    doc.endTransform();
    CHECK(doc.undo());
    CHECK(doc.shapes()[0].points[0] == (PointF{0, 0}));
    CHECK(doc.undo());
    CHECK(doc.shapes().empty());
    CHECK(!doc.canUndo());
}

TEST(ink_untouched_transform_leaves_no_step) {
    InkDocument doc;
    draw(doc, InkTool::Rectangle, {10, 10}, {50, 30});
    doc.undo();
    doc.redo();
    draw(doc, InkTool::Line, {0, 0}, {5, 5});
    doc.undo();
    const auto id = doc.shapes()[0].id;
    doc.beginTransform(id);
    doc.moveBy(0, 0);
    doc.endTransform();
    CHECK(doc.canRedo());  // простой щелчок выделением не губит повтор
    doc.moveBy(5, 5);      // вне жеста ничего не меняет
    CHECK(doc.shapes()[0].points[0] == (PointF{10, 10}));
}

TEST(ink_resize_follows_visible_bounds) {
    InkDocument doc;
    draw(doc, InkTool::Rectangle, {10, 10}, {50, 30});
    const auto id = doc.shapes()[0].id;
    REQUIRE(doc.beginTransform(id));
    doc.resizeTo(shapeBounds(doc.shapes()[0]));
    CHECK(doc.shapes()[0].points[1] == (PointF{50, 30}));
    doc.resizeTo({100, 100, 1, 1});  // схлопывание не должно терять форму
    doc.resizeTo({0, 0, 84, 44});
    doc.endTransform();
    CHECK(doc.shapes()[0].points[0] == (PointF{2, 2}));
    CHECK(doc.shapes()[0].points[1] == (PointF{82, 42}));
    CHECK(shapeBounds(doc.shapes()[0]) == (RectF{0, 0, 84, 44}));
    CHECK(doc.undo());
    CHECK(doc.shapes()[0].points[0] == (PointF{10, 10}));
}

TEST(ink_history_is_limited) {
    InkDocument doc;
    for (int i = 0; i < 260; ++i) draw(doc, InkTool::Line, {0, 0}, {10, static_cast<float>(i)});
    std::size_t steps = 0;
    while (doc.undo()) ++steps;
    CHECK_EQ(steps, InkDocument::kHistoryLimit);
    CHECK_EQ(doc.shapes().size(), 260u - InkDocument::kHistoryLimit);
}

TEST(ink_text_objects) {
    InkDocument doc;
    CHECK_EQ(doc.addText(kStyle, {5, 5}, L""), 0u);
    CHECK_EQ(doc.addText(kStyle, {5, 5}, L"  \n "), 0u);
    const auto id = doc.addText(kStyle, {5, 5}, L"Подпись");
    REQUIRE(id != 0);
    const auto revision = doc.revision();
    doc.setTextSize(id, {120, 30});
    CHECK(doc.canUndo());
    CHECK(shapeBounds(doc.shapes()[0]) == (RectF{5, 5, 120, 30}));
    CHECK(doc.hitTest({100, 20}, 0) == std::optional<std::uint32_t>(id));
    CHECK_EQ(doc.revision(), revision);
    CHECK(doc.setText(id, L"Другое"));
    CHECK(!doc.setText(999, L"нет"));
    doc.undo();
    CHECK(doc.shapes()[0].text == L"Подпись");
    doc.undo();  // setTextSize отдельного шага не добавил
    CHECK(doc.shapes().empty());
    doc.redo();
    CHECK(doc.shapes()[0].textSize == (SizeI{120, 30}));
}

TEST(ink_set_style) {
    InkDocument doc;
    draw(doc, InkTool::Line, {0, 0}, {10, 0});
    const auto id = doc.shapes()[0].id;
    InkStyle green = kStyle;
    green.color = 0xFF00FF00;
    CHECK(doc.setStyle(id, green));
    CHECK(!doc.setStyle(999, green));
    CHECK(doc.shapes()[0].style == green);
    doc.undo();
    CHECK(doc.shapes()[0].style == kStyle);
}

TEST(ink_bounds_and_hit_tests) {
    CHECK(shapeBounds(shapeOf(InkTool::Pen, {{10, 10}})) == (RectF{8, 8, 4, 4}));
    const InkShape rect = shapeOf(InkTool::Rectangle, {{100, 50}, {0, 0}});
    CHECK(shapeBounds(rect) == (RectF{-2, -2, 104, 54}));
    CHECK(hitShape(rect, {0, 25}, 1));
    CHECK(!hitShape(rect, {50, 25}, 1));
    InkShape filled = rect;
    filled.style.filled = true;
    CHECK(hitShape(filled, {50, 25}, 1));
    const InkShape ellipse = shapeOf(InkTool::Ellipse, {{0, 0}, {100, 60}});
    CHECK(hitShape(ellipse, {50, 0}, 1));
    CHECK(!hitShape(ellipse, {50, 30}, 1));
    CHECK(!hitShape(ellipse, {2, 2}, 1));
    const InkShape pen = shapeOf(InkTool::Pen, {{0, 0}, {10, 10}, {20, 0}});
    CHECK(hitShape(pen, {15, 5}, 1));
    CHECK(!hitShape(pen, {10, 0}, 1));
    const RectF arrow = shapeBounds(shapeOf(InkTool::Arrow, {{0, 0}, {100, 0}}));
    CHECK(arrow.h > 4.0f);  // усы выступают за толщину линии
}

TEST(ink_arrow_head_points_back) {
    const ArrowHead h = arrowHead({0, 0}, {100, 0}, 4);
    CHECK(h.left.x < 100 && h.right.x < 100);
    CHECK_NEAR(h.left.y, -h.right.y, 1e-3);
    CHECK(std::fabs(h.left.y) > 2);
    const ArrowHead zero = arrowHead({5, 5}, {5, 5}, 4);
    CHECK(zero.left == (PointF{5, 5}));
    CHECK(zero.right == (PointF{5, 5}));
}

TEST(ink_smooth_stroke_drops_close_points) {
    CHECK(smoothStroke({}).empty());
    CHECK(smoothStroke({{1, 1}}).empty());
    const auto two = smoothStroke({{0, 0}, {30, 0}});
    REQUIRE(two.size() == 1);
    CHECK(two[0].end == (PointF{30, 0}));
    CHECK_NEAR(two[0].c1.y, 0, 1e-6);
    const auto dense = smoothStroke({{0, 0}, {0.2f, 0}, {0.4f, 0}, {10, 0}, {10.1f, 0}, {20, 0}, {20.3f, 0}});
    REQUIRE(dense.size() == 2);
    CHECK(dense.back().end == (PointF{20.3f, 0}));  // конец штриха сохраняется точно
}
