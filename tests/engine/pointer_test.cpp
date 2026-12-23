// Чьи сочетания клавиш показывать: только окна, которое попадает в источник.
#include "../../src/engine/render/pointer_tracker.h"
#include "capture_checks.h"

using namespace sk;
using namespace capcheck;

TEST(pointer_region_takes_keys_only_from_window_inside_it) {
    TestWindow window(80, 80, 320, 240);
    REQUIRE(window.ready());
    const auto monitor = monitorOf(window.hwnd());
    REQUIRE(monitor.has_value());
    const PointI origin = placeOn(window, *monitor);
    const auto region = [&](RectI rect) { return CaptureTarget::regionOn(monitor->device, rect); };
    const SizeI screen = monitor->bounds.size();

    CHECK(windowFeedsTarget(region({origin.x + 10, origin.y + 10, 50, 40}), window.hwnd()));
    CHECK(windowFeedsTarget(region({origin.x + 300, origin.y, 100, 100}), window.hwnd()));  // заходит краем
    CHECK(!windowFeedsTarget(region({origin.x + 320, origin.y, 100, 100}), window.hwnd()));  // только рядом
    CHECK(!windowFeedsTarget(region({screen.w - 40, screen.h - 40, 40, 40}), window.hwnd()));
    CHECK(!windowFeedsTarget(region({screen.w + 10, 0, 40, 40}), window.hwnd()));  // область за экраном
    CHECK(!windowFeedsTarget(region({origin.x, origin.y, 50, 40}), nullptr));

    CHECK(windowFeedsTarget(CaptureTarget::monitor(monitor->device), window.hwnd()));
    CHECK(windowFeedsTarget(CaptureTarget::ofWindow(window.hwnd()), window.hwnd()));
    CHECK(!windowFeedsTarget(CaptureTarget{}, window.hwnd()));
}
