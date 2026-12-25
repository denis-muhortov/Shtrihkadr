#include "../check.h"

#include "../../src/core/geometry/frame_strips.h"

using namespace sk;

namespace {

constexpr RectI kScreen{0, 0, 1920, 1080};
constexpr FrameMetrics kMetrics{2, 4, 22};

const FrameStrip& side(const FrameStrips& strips, FrameSide which) { return strips[static_cast<std::size_t>(which)]; }

// Закрашенная часть в координатах рабочего стола.
RectI part(const FrameStrip& strip, int index) {
    return strip.parts[static_cast<std::size_t>(index)].offset(strip.window.x, strip.window.y);
}

bool noneOverlaps(const FrameStrips& strips) {
    for (const auto& strip : strips) {
        if (strip.overlaps) return false;
        for (int i = 0; i < 3; ++i) {
            if (!part(strip, i).empty() && !strip.window.contains(part(strip, i))) return false;
        }
    }
    return true;
}

}  // namespace

TEST(frame_strips_region_in_the_middle_is_framed_outside) {
    const RectI source{100, 200, 400, 300};
    const auto s = frameStrips(source, kScreen, kMetrics, false);
    CHECK(side(s, FrameSide::Top).window == (RectI{96, 196, 408, 4}));
    CHECK(side(s, FrameSide::Bottom).window == (RectI{96, 500, 408, 4}));
    CHECK(side(s, FrameSide::Left).window == (RectI{96, 200, 4, 300}));
    CHECK(side(s, FrameSide::Right).window == (RectI{500, 200, 4, 300}));
    // Линия вплотную к источнику, уголки утолщены наружу.
    CHECK(part(side(s, FrameSide::Top), 0) == (RectI{96, 198, 408, 2}));
    CHECK(part(side(s, FrameSide::Bottom), 0) == (RectI{96, 500, 408, 2}));
    CHECK(part(side(s, FrameSide::Left), 0) == (RectI{98, 200, 2, 300}));
    CHECK(part(side(s, FrameSide::Right), 0) == (RectI{500, 200, 2, 300}));
    CHECK(part(side(s, FrameSide::Top), 1) == (RectI{96, 196, 22, 4}));
    CHECK(part(side(s, FrameSide::Top), 2) == (RectI{482, 196, 22, 4}));
    // Вертикальное плечо продолжает угол, занятый горизонтальной полосой: всего те же 22.
    CHECK(part(side(s, FrameSide::Left), 1) == (RectI{96, 200, 4, 18}));
    CHECK(part(side(s, FrameSide::Left), 2) == (RectI{96, 482, 4, 18}));
    CHECK(part(side(s, FrameSide::Right), 2) == (RectI{500, 482, 4, 18}));
    CHECK(noneOverlaps(s));
}

TEST(frame_strips_side_at_monitor_edge_is_pressed_inside) {
    const auto top = frameStrips({100, 0, 400, 300}, kScreen, kMetrics, false);
    CHECK(side(top, FrameSide::Top).window == (RectI{96, 0, 408, 4}));
    CHECK(part(side(top, FrameSide::Top), 0) == (RectI{96, 0, 408, 2}));
    CHECK(side(top, FrameSide::Top).overlaps);
    CHECK(!side(top, FrameSide::Bottom).overlaps);
    CHECK(!side(top, FrameSide::Left).overlaps);
    CHECK(!side(top, FrameSide::Right).overlaps);

    const auto bottom = frameStrips({100, 780, 400, 300}, kScreen, kMetrics, false);
    CHECK(part(side(bottom, FrameSide::Bottom), 0) == (RectI{96, 1078, 408, 2}));
    CHECK(side(bottom, FrameSide::Bottom).overlaps);
    CHECK(!side(bottom, FrameSide::Top).overlaps);

    const auto left = frameStrips({0, 200, 400, 300}, kScreen, kMetrics, false);
    CHECK(side(left, FrameSide::Left).window == (RectI{0, 200, 4, 300}));
    CHECK(part(side(left, FrameSide::Left), 0) == (RectI{0, 200, 2, 300}));
    CHECK(side(left, FrameSide::Left).overlaps);
    CHECK(side(left, FrameSide::Top).window == (RectI{0, 196, 404, 4}));
    CHECK(!side(left, FrameSide::Right).overlaps);

    const auto right = frameStrips({1520, 200, 400, 300}, kScreen, kMetrics, false);
    CHECK(part(side(right, FrameSide::Right), 0) == (RectI{1918, 200, 2, 300}));
    CHECK(side(right, FrameSide::Right).overlaps);
    CHECK(!side(right, FrameSide::Left).overlaps);
}

TEST(frame_strips_near_edge_keeps_line_off_the_source) {
    // До края 2 пикселя: линия помещается целиком, поверх источника только утолщение уголков.
    const auto s = frameStrips({100, 2, 400, 300}, kScreen, kMetrics, false);
    CHECK(side(s, FrameSide::Top).window == (RectI{96, 0, 408, 4}));
    CHECK(part(side(s, FrameSide::Top), 0) == (RectI{96, 0, 408, 2}));
    CHECK(side(s, FrameSide::Top).overlaps);
}

TEST(frame_strips_whole_monitor_is_framed_inside) {
    const auto s = frameStrips(kScreen, kScreen, kMetrics, true);
    CHECK(side(s, FrameSide::Top).window == (RectI{0, 0, 1920, 4}));
    CHECK(side(s, FrameSide::Bottom).window == (RectI{0, 1076, 1920, 4}));
    CHECK(side(s, FrameSide::Left).window == (RectI{0, 4, 4, 1072}));
    CHECK(side(s, FrameSide::Right).window == (RectI{1916, 4, 4, 1072}));
    CHECK(part(side(s, FrameSide::Top), 0) == (RectI{0, 0, 1920, 2}));
    CHECK(part(side(s, FrameSide::Bottom), 0) == (RectI{0, 1078, 1920, 2}));
    CHECK(part(side(s, FrameSide::Left), 0) == (RectI{0, 4, 2, 1072}));
    CHECK(part(side(s, FrameSide::Right), 0) == (RectI{1918, 4, 2, 1072}));
    for (const auto& strip : s) CHECK(strip.overlaps);
    // То же без признака «внутри»: наружу выйти некуда.
    const auto pressed = frameStrips(kScreen, kScreen, kMetrics, false);
    for (std::size_t i = 0; i < 4; ++i) CHECK(pressed[i].window == s[i].window);
}

TEST(frame_strips_maximized_and_snapped_window_stay_above_taskbar) {
    constexpr RectI work{0, 0, 1920, 1040};
    const RectI maximized{0, 0, 1920, 1040};
    CHECK(windowFrameBounds(maximized, kScreen, work) == work);
    const auto s = frameStrips(maximized, windowFrameBounds(maximized, kScreen, work), kMetrics, false);
    CHECK(side(s, FrameSide::Bottom).window == (RectI{0, 1036, 1920, 4}));
    CHECK(side(s, FrameSide::Top).window == (RectI{0, 0, 1920, 4}));
    for (const auto& strip : s) CHECK(strip.overlaps);

    CHECK(windowFrameBounds({0, 0, 960, 1040}, kScreen, work) == work);
    // Полноэкранное окно закрывает панель задач: границы — монитор.
    CHECK(windowFrameBounds(kScreen, kScreen, work) == kScreen);
    // Каждая сторона решается отдельно: панель задач слева, окно под неё заходит.
    CHECK(windowFrameBounds({20, 100, 500, 500}, kScreen, {60, 0, 1860, 1080}) == kScreen);
    CHECK(windowFrameBounds({100, 100, 500, 500}, kScreen, {60, 0, 1860, 1040}) == (RectI{60, 0, 1860, 1040}));
}

TEST(frame_strips_second_monitor_with_negative_coordinates) {
    constexpr RectI left{-2560, -200, 2560, 1440};
    const auto s = frameStrips({-2560, -100, 800, 600}, left, kMetrics, false);
    CHECK(side(s, FrameSide::Top).window == (RectI{-2560, -104, 804, 4}));
    CHECK(side(s, FrameSide::Left).window == (RectI{-2560, -100, 4, 600}));
    CHECK(side(s, FrameSide::Right).window == (RectI{-1760, -100, 4, 600}));
    CHECK(side(s, FrameSide::Left).overlaps);
    CHECK(!side(s, FrameSide::Right).overlaps);
}

TEST(frame_strips_scale_150) {
    const FrameMetrics metrics{toPhysical(2, 144), toPhysical(4, 144), toPhysical(22, 144)};
    const auto s = frameStrips({300, 300, 600, 450}, kScreen, metrics, false);
    CHECK(side(s, FrameSide::Top).window == (RectI{294, 294, 612, 6}));
    CHECK(part(side(s, FrameSide::Top), 0) == (RectI{294, 297, 612, 3}));
    CHECK(part(side(s, FrameSide::Top), 1) == (RectI{294, 294, 33, 6}));
    CHECK(part(side(s, FrameSide::Left), 1) == (RectI{294, 300, 6, 27}));
}

TEST(frame_strips_tiny_region_shortens_corners) {
    const auto s = frameStrips({100, 100, 10, 10}, kScreen, kMetrics, false);
    CHECK(side(s, FrameSide::Top).window == (RectI{96, 96, 18, 4}));
    CHECK(part(side(s, FrameSide::Top), 1) == (RectI{96, 96, 9, 4}));
    CHECK(part(side(s, FrameSide::Top), 2) == (RectI{105, 96, 9, 4}));
    CHECK(part(side(s, FrameSide::Left), 1) == (RectI{96, 100, 4, 5}));
    CHECK(part(side(s, FrameSide::Left), 2) == (RectI{96, 105, 4, 5}));
    CHECK(noneOverlaps(s));
}

TEST(frame_strips_empty_or_outside_source_has_no_strips) {
    for (const RectI source : {RectI{}, RectI{100, 100, 0, 50}, RectI{5000, 5000, 100, 100}}) {
        for (const auto& strip : frameStrips(source, kScreen, kMetrics, false)) {
            CHECK(strip.window.empty());
            CHECK(!strip.overlaps);
        }
    }
}
