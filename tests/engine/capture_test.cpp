// Захват искусственных окон: цвета и границы, перекрытие, исключение из захвата, события источника.
#include <algorithm>
#include <cstring>
#include <functional>
#include <mutex>
#include <vector>

#include "../../src/engine/capture/gpu_lock.h"
#include "../../src/engine/platform/clock.h"
#include "capture_checks.h"

using namespace sk;
using namespace capcheck;

namespace {

constexpr std::uint32_t kCover = 0xFF0080;

// Чтение своим кодом, без композитора: тест захвата не должен зависеть от него.
std::optional<Image> readFrame(const GraphicsDevice& device, const SourceFrame& frame) {
    D3D11_TEXTURE2D_DESC desc{};
    frame.texture->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    desc.MiscFlags = 0;
    winrt::com_ptr<ID3D11Texture2D> staging;
    if (FAILED(device.d3d->CreateTexture2D(&desc, nullptr, staging.put()))) return std::nullopt;
    const GpuLock lock(device);
    device.context->CopyResource(staging.get(), frame.texture.get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(device.context->Map(staging.get(), 0, D3D11_MAP_READ, 0, &mapped))) return std::nullopt;
    Image image(SizeI{static_cast<int>(desc.Width), static_cast<int>(desc.Height)});
    for (int y = 0; y < image.size.h; ++y) {
        std::memcpy(image.row(y),
                    static_cast<const std::uint8_t*>(mapped.pData) + static_cast<std::size_t>(y) * mapped.RowPitch,
                    static_cast<std::size_t>(image.stride()));
    }
    device.context->Unmap(staging.get(), 0);
    return image;
}

// Снимать, пока картинка не станет ожидаемой; в ответе последняя полученная.
std::optional<Image> grabUntil(const std::shared_ptr<GraphicsDevice>& device, const CaptureTarget& target,
                               const std::function<bool(const Image&)>& expected) {
    std::optional<Image> last;
    Error error;
    until([&] {
        const auto frame = captureOnce(device, target);
        if (!frame) {
            error = frame.error();
            return false;
        }
        last = readFrame(*device, *frame);
        return last && expected(*last);
    });
    if (!last) {
        std::printf("  захват не дал кадра: %s, %08X\n", errorName(error.code), static_cast<unsigned>(error.native));
    }
    return last;
}

struct EventLog {
    std::mutex mutex;
    std::vector<SourceEvent> events;

    void add(SourceEvent event) {
        const std::lock_guard lock(mutex);
        events.push_back(event);
    }
    bool has(SourceEvent event) {
        const std::lock_guard lock(mutex);
        return std::find(events.begin(), events.end(), event) != events.end();
    }
    std::size_t size() {
        const std::lock_guard lock(mutex);
        return events.size();
    }
};

// Окно поверх сетки видно в захвате монитора, а после исключения — только то, что под ним.
void excludedWindowStaysOut(TestWindow::Surface surface) {
    const auto device = captureDevice();
    if (!device) return;
    TestWindow base(80, 80, 320, 240);
    TestWindow cover(80, 80, 320, 240, surface, kCover);
    REQUIRE(base.ready());
    REQUIRE(cover.ready());
    const auto monitor = monitorOf(base.hwnd());
    REQUIRE(monitor.has_value());
    const auto target = CaptureTarget::monitor(monitor->device);
    const PointI origin = placeOn(base, *monitor);
    const PointI middle{origin.x + 160, origin.y + 100};

    // Без этого проверка ниже ничего не доказывает: окно могло не попасть в кадр и само по себе.
    const auto before = grabUntil(device, target,
                                  [&](const Image& image) { return pixelIs(image, middle.x, middle.y, kCover); });
    REQUIRE(before.has_value());
    CHECK(pixelIs(*before, middle.x, middle.y, kCover));

    const bool excluded = cover.excludeFromCapture();
    if (!excluded) std::printf("  SetWindowDisplayAffinity отказала: %lu\n", ::GetLastError());
    REQUIRE(excluded);
    cover.settle();
    const auto after =
        grabUntil(device, target, [&](const Image& image) { return wrongCells(image, base, origin) == 0; });
    REQUIRE(after.has_value());
    CHECK_EQ(wrongCells(*after, base, origin), 0);
}

}  // namespace

TEST(capture_window_shows_cell_colors) {
    const auto device = captureDevice();
    if (!device) return;
    TestWindow window(80, 80, 320, 240);
    REQUIRE(window.ready());
    const auto image = grabUntil(device, CaptureTarget::ofWindow(window.hwnd()),
                                 [&](const Image& frame) { return wrongCells(frame, window) == 0; });
    REQUIRE(image.has_value());
    CHECK(image->size == (SizeI{320, 240}));
    CHECK_EQ(wrongCells(*image, window), 0);
}

TEST(capture_monitor_shows_window_at_its_place) {
    const auto device = captureDevice();
    if (!device) return;
    TestWindow window(80, 80, 320, 240);
    REQUIRE(window.ready());
    const auto monitor = monitorOf(window.hwnd());
    REQUIRE(monitor.has_value());
    const PointI origin = placeOn(window, *monitor);
    const auto image = grabUntil(device, CaptureTarget::monitor(monitor->device),
                                 [&](const Image& frame) { return wrongCells(frame, window, origin) == 0; });
    REQUIRE(image.has_value());
    CHECK(image->size == monitor->bounds.size());
    CHECK_EQ(wrongCells(*image, window, origin), 0);
}

TEST(capture_region_is_pixel_exact) {
    const auto device = captureDevice();
    if (!device) return;
    TestWindow window(80, 80, 320, 240);
    REQUIRE(window.ready());
    const auto monitor = monitorOf(window.hwnd());
    REQUIRE(monitor.has_value());
    const PointI origin = placeOn(window, *monitor);

    // Нечётный участок вокруг угла четырёх клеток: 5 пикселей слева от границы и 3 выше неё.
    const int column = window.cellRect(1, 0).x;
    const int line = window.cellRect(0, 1).y;
    const RectI region{origin.x + column - 5, origin.y + line - 3, 11, 7};
    const auto wrong = [](const Image& frame) {
        int count = 0;
        for (int y = 0; y < frame.size.h; ++y) {
            for (int x = 0; x < frame.size.w; ++x) {
                if (!pixelIs(frame, x, y, TestWindow::cellColor(x < 5 ? 0 : 1, y < 3 ? 0 : 1))) ++count;
            }
        }
        return count;
    };
    const auto image = grabUntil(device, CaptureTarget::regionOn(monitor->device, region),
                                 [&](const Image& frame) { return wrong(frame) == 0; });
    REQUIRE(image.has_value());
    CHECK(image->size == (SizeI{11, 7}));
    CHECK_EQ(wrong(*image), 0);
}

// Другой дисплей под тем же именем и смена разрешения под областью не остаются незамеченными.
TEST(capture_target_notices_another_display) {
    const auto monitors = enumerateMonitors();
    REQUIRE(!monitors.empty());
    const MonitorInfo& monitor = monitors.front();
    CaptureTarget screen = CaptureTarget::monitor(monitor.device);
    CHECK(inspectTarget(screen).status == TargetStatus::Ready);
    CHECK(inspectTarget(screen).geometry.monitor == SizeI{});
    const auto region = inspectTarget(CaptureTarget::regionOn(monitor.device, {0, 0, 100, 80}));
    CHECK(region.geometry.monitor == monitor.bounds.size());

    if (monitor.ids.empty()) {
        std::printf("  ПРОПУСК: Windows не сообщает путь дисплея\n");
        return;
    }
    CHECK_EQ(screen.monitorId == monitor.ids.front(), true);
    screen.monitorId = L"\\\\?\\DISPLAY#OTHER#1";
    CHECK(inspectTarget(screen).status == TargetStatus::Gone);
    CHECK(videoOrigin(screen).onMonitor.empty());
    screen.monitorId.clear();
    CHECK(inspectTarget(screen).status == TargetStatus::Ready);
}

TEST(capture_window_ignores_overlapping_window) {
    const auto device = captureDevice();
    if (!device) return;
    TestWindow window(80, 80, 320, 240);
    TestWindow cover(120, 120, 160, 120, TestWindow::Surface::Solid, kCover);
    REQUIRE(window.ready());
    REQUIRE(cover.ready());
    const auto monitor = monitorOf(window.hwnd());
    REQUIRE(monitor.has_value());
    const PointI at = placeOn(cover, *monitor);
    const auto desktop =
        grabUntil(device, CaptureTarget::monitor(monitor->device),
                  [&](const Image& frame) { return pixelIs(frame, at.x + 80, at.y + 60, kCover); });
    REQUIRE(desktop.has_value());
    CHECK(pixelIs(*desktop, at.x + 80, at.y + 60, kCover));

    const auto own = grabUntil(device, CaptureTarget::ofWindow(window.hwnd()),
                               [&](const Image& frame) { return wrongCells(frame, window) == 0; });
    REQUIRE(own.has_value());
    CHECK_EQ(wrongCells(*own, window), 0);
}

TEST(capture_excluded_window_is_not_in_monitor_capture) { excludedWindowStaysOut(TestWindow::Surface::Solid); }

TEST(capture_excluded_composition_window_is_not_in_monitor_capture) {
    excludedWindowStaysOut(TestWindow::Surface::Composition);
}

TEST(capture_excluded_layered_window_is_not_in_monitor_capture) {
    excludedWindowStaysOut(TestWindow::Surface::Layered);
}

TEST(capture_source_reports_resize_minimize_and_close) {
    const auto device = captureDevice();
    if (!device) return;
    TestWindow window(80, 80, 320, 240);
    REQUIRE(window.ready());
    EventLog log;  // раньше источника: обратные вызовы идут до его остановки
    auto opened = FrameSource::open(device, CaptureTarget::ofWindow(window.hwnd()),
                                    [&log](SourceEvent event, Error) { log.add(event); });
    REQUIRE(opened.ok());
    FrameSource& source = **opened;
    CHECK(until([&] { return log.has(SourceEvent::FirstFrame); }));

    window.resize(400, 300);
    CHECK(until([&] {
        const auto frame = source.latest();
        return frame && frame->geometry.size == SizeI{400, 300};
    }));
    CHECK(log.has(SourceEvent::GeometryChanged));
    CHECK(source.state().geometry.size == (SizeI{400, 300}));

    window.minimize();
    CHECK(until([&] { return log.has(SourceEvent::Minimized); }));
    CHECK(source.state().status == TargetStatus::Minimized);
    CHECK(source.waitFresh(now(), 300).error().code == ErrorCode::SourceMinimized);

    window.restore();
    CHECK(until([&] { return log.has(SourceEvent::Restored); }));
    CHECK(source.state().status == TargetStatus::Ready);
    CHECK(source.waitFresh(now(), 1000).ok());
    CHECK(!log.has(SourceEvent::Closed));

    window.close();
    CHECK(until([&] { return log.has(SourceEvent::Closed); }));
    CHECK(source.state().status == TargetStatus::Gone);
    CHECK(source.waitFresh(now(), 300).error().code == ErrorCode::SourceUnavailable);

    source.stop();
    const std::size_t count = log.size();
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    CHECK_EQ(log.size(), count);
}

TEST(capture_once_refuses_minimized_and_missing_window) {
    const auto device = captureDevice();
    if (!device) return;
    TestWindow window(80, 80, 320, 240);
    REQUIRE(window.ready());
    const auto target = CaptureTarget::ofWindow(window.hwnd());
    window.minimize();
    CHECK(captureOnce(device, target).error().code == ErrorCode::SourceMinimized);
    window.close();
    CHECK(captureOnce(device, target).error().code == ErrorCode::SourceUnavailable);
}

TEST(capture_thumbnail_scales_window_and_monitor) {
    TestWindow window(80, 80, 320, 240);
    REQUIRE(window.ready());
    const auto thumbnail = captureThumbnail(CaptureTarget::ofWindow(window.hwnd()), {160, 160});
    REQUIRE(thumbnail.ok());
    CHECK(thumbnail->size == (SizeI{160, 120}));
    int wrong = 0;
    for (int row = 0; row < TestWindow::kRows; ++row) {
        for (int column = 0; column < TestWindow::kColumns; ++column) {
            const PointI at = window.cellCenter(column, row);
            if (!pixelIs(*thumbnail, at.x / 2, at.y / 2, TestWindow::cellColor(column, row), 12)) ++wrong;
        }
    }
    CHECK_EQ(wrong, 0);

    const auto monitor = monitorOf(window.hwnd());
    REQUIRE(monitor.has_value());
    const auto screen = captureThumbnail(CaptureTarget::monitor(monitor->device), {320, 180});
    REQUIRE(screen.ok());
    CHECK(!screen->empty());
    CHECK(screen->size.w <= 320 && screen->size.h <= 180);

    CHECK(captureThumbnail(CaptureTarget{}, {160, 160}).error().code == ErrorCode::InvalidArgument);
    const auto target = CaptureTarget::ofWindow(window.hwnd());
    window.minimize();
    CHECK(captureThumbnail(target, {160, 160}).error().code == ErrorCode::SourceMinimized);
}
