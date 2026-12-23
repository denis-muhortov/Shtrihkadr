#include "../check.h"

#include <cmath>

#include "../../src/core/geometry/region_editor.h"

using namespace sk;

namespace {
constexpr int kRadius = 6;

void drag(RegionEditor& e, PointI from, PointI to) {
    e.beginDrag(from, kRadius);
    e.dragTo(to);
    e.endDrag();
}
RectI rectOf(const RegionEditor& e) { return e.rect().value_or(RectI{}); }
}  // namespace

TEST(region_new_selection_in_physical_pixels) {
    RegionEditor e({1920, 1080});
    CHECK(!e.rect());
    CHECK(!e.canConfirm());
    drag(e, {10, 10}, {810, 610});
    CHECK(rectOf(e) == (RectI{10, 10, 800, 600}));
    CHECK(e.canConfirm());
    CHECK(!e.dragging());
    CHECK(!e.hitEdge());
}

TEST(region_selection_normalizes_any_direction) {
    RegionEditor e({1920, 1080});
    drag(e, {300, 200}, {100, 50});
    CHECK(rectOf(e) == (RectI{100, 50, 200, 150}));
}

TEST(region_minimal_size_cannot_be_confirmed) {
    RegionEditor e({1920, 1080});
    drag(e, {10, 10}, {17, 100});
    CHECK(!e.canConfirm());
    drag(e, {500, 500}, {508, 508});
    CHECK(e.canConfirm());
    drag(e, {900, 900}, {900, 900});  // щелчок без движения — пустое выделение
    CHECK(!e.rect());
    CHECK(!e.canConfirm());
}

TEST(region_stops_at_monitor_edge) {
    RegionEditor e({1000, 800});
    drag(e, {900, 700}, {1500, -40});
    CHECK(rectOf(e) == (RectI{900, 0, 100, 700}));
    CHECK(e.hitEdge());
}

TEST(region_has_eight_handles) {
    RegionEditor e({1920, 1080}, RectI{100, 100, 200, 100});
    const RectI r{100, 100, 200, 100};
    const RegionHandle handles[] = {RegionHandle::TopLeft,     RegionHandle::Top,    RegionHandle::TopRight,
                                    RegionHandle::Right,       RegionHandle::BottomRight,
                                    RegionHandle::Bottom,      RegionHandle::BottomLeft, RegionHandle::Left};
    for (const auto h : handles) {
        const PointI c = RegionEditor::handleCenter(r, h);
        CHECK(e.hitTest(c, kRadius) == h);
        CHECK(e.hitTest({c.x + 3, c.y - 3}, kRadius) == h);
    }
    CHECK(RegionEditor::handleCenter(r, RegionHandle::BottomRight) == (PointI{300, 200}));
    CHECK(RegionEditor::handleCenter(r, RegionHandle::Top) == (PointI{200, 100}));
    CHECK(e.hitTest({150, 130}, kRadius) == RegionHandle::Move);
    CHECK(e.hitTest({800, 800}, kRadius) == RegionHandle::New);
}

TEST(region_tiny_frame_can_still_be_moved) {
    RegionEditor e({1920, 1080}, RectI{100, 100, 10, 10});
    CHECK(e.hitTest({105, 105}, 8) == RegionHandle::Move);
    CHECK(e.hitTest({100, 100}, 8) == RegionHandle::TopLeft);
}

TEST(region_corner_drag_across_opposite_side) {
    RegionEditor e({1920, 1080}, RectI{100, 100, 200, 100});
    drag(e, {100, 100}, {400, 350});  // левый верхний за правый нижний
    CHECK(rectOf(e) == (RectI{300, 200, 100, 150}));
}

TEST(region_edge_drag_changes_one_side_and_crosses) {
    RegionEditor e({1920, 1080}, RectI{100, 100, 200, 100});
    drag(e, {300, 150}, {350, 900});
    CHECK(rectOf(e) == (RectI{100, 100, 250, 100}));
    drag(e, {350, 150}, {40, 150});
    CHECK(rectOf(e) == (RectI{40, 100, 60, 100}));
}

TEST(region_handle_grab_offset_does_not_jump) {
    RegionEditor e({1920, 1080}, RectI{100, 100, 200, 100});
    e.beginDrag({303, 203}, kRadius);
    e.dragTo({303, 203});
    CHECK(rectOf(e) == (RectI{100, 100, 200, 100}));
    e.dragTo({313, 213});
    e.endDrag();
    CHECK(rectOf(e) == (RectI{100, 100, 210, 110}));
}

TEST(region_move_stops_at_edge) {
    RegionEditor e({1000, 800}, RectI{100, 100, 200, 100});
    drag(e, {150, 130}, {170, 150});
    CHECK(rectOf(e) == (RectI{120, 120, 200, 100}));
    CHECK(!e.hitEdge());
    drag(e, {170, 150}, {2000, -500});
    CHECK(rectOf(e) == (RectI{800, 0, 200, 100}));
    CHECK(e.hitEdge());
}

TEST(region_escape_restores_frame_before_drag) {
    RegionEditor e({1000, 800}, RectI{100, 100, 200, 100});
    e.beginDrag({600, 600}, kRadius);
    e.dragTo({700, 700});
    CHECK(e.dragging());
    e.cancelDrag();
    CHECK(!e.dragging());
    CHECK(rectOf(e) == (RectI{100, 100, 200, 100}));
    e.dragTo({10, 10});  // без захвата ничего не меняет
    CHECK(rectOf(e) == (RectI{100, 100, 200, 100}));
}

TEST(region_nudge_moves_by_pixels_and_stops) {
    RegionEditor e({1000, 800}, RectI{5, 5, 100, 100});
    e.nudge(1, 0);
    CHECK(rectOf(e) == (RectI{6, 5, 100, 100}));
    e.nudge(-10, 10);
    CHECK(rectOf(e) == (RectI{0, 15, 100, 100}));
    CHECK(e.hitEdge());
    e.nudge(1, 1);
    CHECK(!e.hitEdge());
}

TEST(region_manual_size) {
    RegionEditor e({1000, 800}, RectI{900, 700, 50, 50});
    CHECK(e.setSize({800, 600}));
    CHECK(rectOf(e) == (RectI{200, 200, 800, 600}));
    CHECK(!e.setSize({1001, 10}));
    CHECK(!e.setSize({0, 10}));
    CHECK(rectOf(e) == (RectI{200, 200, 800, 600}));
    RegionEditor empty({1000, 800});
    CHECK(empty.setSize({100, 100}));
    CHECK(rectOf(empty) == (RectI{450, 350, 100, 100}));
}

TEST(region_aspect_ratio_is_pixel_exact) {
    struct Ratio { RegionAspect aspect; int a, b; };
    for (const Ratio r : {Ratio{RegionAspect::Wide16x9, 16, 9}, Ratio{RegionAspect::Classic4x3, 4, 3},
                          Ratio{RegionAspect::Square, 1, 1}}) {
        RegionEditor e({1920, 1080});
        e.setAspect(r.aspect);
        CHECK(e.aspect() == r.aspect);
        e.beginDrag({200, 200}, kRadius);
        for (int step = 1; step < 700; step += 13) {
            e.dragTo({200 + step, 200 + step / 3});
            const RectI got = rectOf(e);
            CHECK(std::abs(got.h - static_cast<double>(got.w) * r.b / r.a) <= 0.5);
            CHECK((RectI{0, 0, 1920, 1080}.contains(got)));
        }
        e.endDrag();
    }
}

TEST(region_aspect_stays_inside_monitor) {
    RegionEditor e({1000, 800});
    e.setAspect(RegionAspect::Wide16x9);
    drag(e, {100, 700}, {990, 790});
    const RectI r = rectOf(e);
    CHECK_EQ(r.x, 100);
    CHECK_EQ(r.y, 700);
    CHECK_EQ(r.h, 100);
    CHECK_EQ(r.w, 177);
    CHECK(e.hitEdge());
    drag(e, {500, 100}, {-400, 2000});
    CHECK((RectI{0, 0, 1000, 800}.contains(rectOf(e))));
    CHECK_EQ(rectOf(e).right(), 500);
}

TEST(region_aspect_edge_handle_keeps_ratio) {
    RegionEditor e({1920, 1080}, RectI{100, 400, 160, 90});
    e.setAspect(RegionAspect::Wide16x9);
    drag(e, {260, 445}, {420, 445});
    CHECK(rectOf(e) == (RectI{100, 355, 320, 180}));
    drag(e, {260, 355}, {260, -100});
    const RectI r = rectOf(e);
    CHECK((RectI{0, 0, 1920, 1080}.contains(r)));
    CHECK_EQ(r.bottom(), 535);
    CHECK(std::abs(r.h - r.w * 9.0 / 16) <= 0.5);
}

TEST(region_set_aspect_adjusts_current_frame) {
    RegionEditor e({1920, 1080}, RectI{0, 0, 1600, 200});
    e.setAspect(RegionAspect::Square);
    const RectI r = rectOf(e);
    CHECK_EQ(r.w, r.h);
    CHECK_EQ(r.w, 1080);
    CHECK((RectI{0, 0, 1920, 1080}.contains(r)));
    e.setAspect(RegionAspect::Free);
    CHECK(rectOf(e) == r);
}

TEST(region_initial_frame_is_clipped_to_portrait_monitor) {
    RegionEditor e({1080, 1920}, RectI{1000, 1800, 500, 500});
    CHECK(rectOf(e) == (RectI{1000, 1800, 80, 120}));
    RegionEditor out({1080, 1920}, RectI{2000, 0, 10, 10});
    CHECK(!out.rect());
}
