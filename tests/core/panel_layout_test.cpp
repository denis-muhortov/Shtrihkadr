#include <vector>

#include "../../src/core/ui/panel_layout.h"
#include "../check.h"

using namespace sk;

static MonitorArea mainMonitor() { return {"A", {0, 0, 1920, 1080}, {0, 0, 1920, 1040}, 96, true}; }
static MonitorArea leftMonitor() { return {"B", {-2560, -200, 2560, 1440}, {-2560, -200, 2560, 1400}, 144, false}; }
static std::vector<MonitorArea> both() { return {leftMonitor(), mainMonitor()}; }

TEST(panel_default_is_top_center_with_margin) {
    CHECK(defaultPanelRect(mainMonitor(), {400, 56}) == (RectI{760, 16, 400, 56}));
    // 150%: размер и отступ в физических пикселях, начало отрицательное.
    CHECK(defaultPanelRect(leftMonitor(), {400, 56}) == (RectI{-1580, -176, 600, 84}));
}

TEST(panel_wider_than_work_area_is_shrunk) {
    const MonitorArea narrow{"N", {0, 0, 300, 800}, {0, 0, 300, 760}, 96, true};
    CHECK(defaultPanelRect(narrow, {400, 56}) == (RectI{0, 16, 300, 56}));
    CHECK(keepVisible({narrow}, {-50, 900, 400, 56}) == (RectI{0, 704, 300, 56}));
}

TEST(panel_monitor_lookup) {
    const auto monitors = both();
    CHECK(monitorAt(monitors, {10, 10})->id == "A");
    CHECK(monitorAt(monitors, {-1, 0})->id == "B");
    CHECK(monitorAt(monitors, {5000, 500})->id == "A");
    CHECK(monitorAt(monitors, {-9000, 0})->id == "B");
    CHECK(primaryMonitor(monitors)->id == "A");
    CHECK(monitorAt({}, {0, 0}) == nullptr);
    CHECK(primaryMonitor({}) == nullptr);
    CHECK(primaryMonitor({leftMonitor()})->id == "B");
}

TEST(panel_keep_visible) {
    const auto monitors = both();
    CHECK(keepVisible(monitors, {100, 100, 400, 56}) == (RectI{100, 100, 400, 56}));
    CHECK(keepVisible(monitors, {1800, 1030, 400, 56}) == (RectI{1520, 984, 400, 56}));
    CHECK(keepVisible(monitors, {-3000, -500, 400, 56}) == (RectI{-2560, -200, 400, 56}));
    CHECK(keepVisible({}, {1, 2, 3, 4}) == (RectI{1, 2, 3, 4}));
}

TEST(panel_restore_unknown_and_saved) {
    const auto monitors = both();
    CHECK(restorePanelRect(monitors, {}, {400, 56}) == defaultPanelRect(mainMonitor(), {400, 56}));
    const PanelPlacement saved{true, "B", 100, 200, DockEdge::None, false};
    CHECK(restorePanelRect(monitors, saved, {400, 56}) == (RectI{-2410, 100, 600, 84}));
    CHECK(restorePanelRect({}, saved, {400, 56}).empty());
}

TEST(panel_restore_missing_monitor_goes_to_primary) {
    const PanelPlacement saved{true, "Z", 5000, 3000, DockEdge::None, false};
    const RectI r = restorePanelRect(both(), saved, {400, 56});
    CHECK(mainMonitor().work.contains(r));
    CHECK(r.size() == (SizeI{400, 56}));
}

TEST(panel_restore_keeps_docked_edge_after_resize) {
    const PanelPlacement right{true, "A", 1500, 300, DockEdge::Right, false};
    CHECK(restorePanelRect({mainMonitor()}, right, {200, 56}) == (RectI{1704, 300, 200, 56}));
    const PanelPlacement bottom{true, "A", 500, 0, DockEdge::Bottom, false};
    CHECK(restorePanelRect({mainMonitor()}, bottom, {400, 56}) == (RectI{500, 968, 400, 56}));
}

TEST(panel_settle_snaps_to_edges) {
    const auto monitors = both();
    RectI top{500, 20, 400, 56};
    PanelPlacement p = settlePanel(monitors, top);
    CHECK(top == (RectI{500, 16, 400, 56}));
    CHECK(p.known);
    CHECK(p.monitor == "A");
    CHECK(p.edge == DockEdge::Top);
    CHECK_EQ(p.x, 500);
    CHECK_EQ(p.y, 16);
    RectI corner{1530, 975, 400, 56};
    p = settlePanel(monitors, corner);
    CHECK(corner == (RectI{1504, 968, 400, 56}));
    CHECK(p.edge == DockEdge::Right);
    RectI free{500, 41, 400, 56};
    p = settlePanel(monitors, free);
    CHECK(free == (RectI{500, 41, 400, 56}));
    CHECK(p.edge == DockEdge::None);
    RectI left{-2540, 300, 600, 84};
    p = settlePanel(monitors, left);
    CHECK(left == (RectI{-2536, 300, 600, 84}));
    CHECK(p.monitor == "B");
    CHECK(p.edge == DockEdge::Left);
    CHECK_EQ(p.x, 16);
    CHECK_EQ(p.y, 333);
    CHECK(restorePanelRect(monitors, p, {400, 56}) == left);
}

TEST(panel_settle_without_monitors_is_unknown) {
    RectI r{1, 2, 3, 4};
    CHECK(!settlePanel({}, r).known);
    CHECK(r == (RectI{1, 2, 3, 4}));
}

TEST(panel_card_opens_towards_more_space) {
    const MonitorArea m = mainMonitor();
    CHECK(placeCard(m, {760, 16, 400, 56}, {300, 200}, 800, 8) == (RectI{800, 80, 300, 200}));
    CHECK(placeCard(m, {760, 968, 400, 56}, {300, 200}, 800, 8) == (RectI{800, 760, 300, 200}));
    CHECK(placeCard(m, {1500, 16, 400, 56}, {300, 200}, 1800, 8) == (RectI{1620, 80, 300, 200}));
}

TEST(panel_card_never_covers_panel_or_leaves_work_area) {
    const MonitorArea portrait{"P", {1920, -400, 1080, 1920}, {1920, -400, 1080, 1872}, 96, false};
    const RectI panel{2000, 600, 400, 56};
    const RectI card = placeCard(portrait, panel, {2000, 3000}, 1000, 8);
    CHECK(portrait.work.contains(card));
    CHECK(intersect(card, panel).empty());
}

TEST(panel_tab_sticks_to_the_nearest_edge) {
    const MonitorArea m = mainMonitor();
    const SizeI tab{64, 28};
    // Панель у верхнего края по центру: язычок под ней, вплотную к краю.
    const RectI top{760, 16, 400, 56};
    CHECK(nearestEdge(m, top) == DockEdge::Top);
    CHECK(tabRect(m, top, tab, DockEdge::Top) == (RectI{928, 0, 64, 28}));
    // В углу, где отступы равны, остаётся верх, а не бок.
    CHECK(nearestEdge(m, {16, 16, 400, 56}) == DockEdge::Top);
    CHECK(nearestEdge(m, {16, 400, 400, 56}) == DockEdge::Left);
    CHECK(nearestEdge(m, {1504, 400, 400, 56}) == DockEdge::Right);
    CHECK(nearestEdge(m, {700, m.work.bottom() - 72, 400, 56}) == DockEdge::Bottom);
    // Вытянутая за край панель ближе всего к нему.
    CHECK(nearestEdge(m, {-30, 400, 400, 56}) == DockEdge::Left);
}

TEST(panel_tab_stays_inside_work_area_on_every_edge) {
    for (const MonitorArea& m : both()) {
        for (const DockEdge edge : {DockEdge::Top, DockEdge::Bottom, DockEdge::Left, DockEdge::Right}) {
            const bool side = edge == DockEdge::Left || edge == DockEdge::Right;
            for (const PointI at : {PointI{m.work.x, m.work.y}, PointI{m.work.right() - 10, m.work.bottom() - 10}}) {
                const RectI tab = tabRect(m, {at.x, at.y, 10, 10}, side ? SizeI{28, 64} : SizeI{64, 28}, edge);
                CHECK(m.work.contains(tab));
                CHECK(nearestEdge(m, tab) == edge);
                // Меняется только размер: язычок не уползает вдоль края от каждой секунды таймера.
                const RectI wider = tabRect(m, tab, side ? SizeI{28, 96} : SizeI{96, 28}, edge);
                CHECK(m.work.contains(wider));
                CHECK(nearestEdge(m, wider) == edge);
            }
        }
    }
}

TEST(panel_opens_from_a_moved_tab_near_it) {
    const MonitorArea m = mainMonitor();
    const SizeI size{400, 56};
    const RectI left = panelFromTab(m, {0, 500, 28, 64}, size, DockEdge::Left);
    CHECK(left == (RectI{16, 504, 400, 56}));
    const RectI top = panelFromTab(m, {928, 0, 64, 28}, size, DockEdge::Top);
    CHECK(top == (RectI{760, 16, 400, 56}));
    // У самого угла панель целиком остаётся на экране.
    CHECK(m.work.contains(panelFromTab(m, {1840, 0, 64, 28}, size, DockEdge::Top)));
}
