#pragma once
// Общие проверки тестов захвата и снимков: пиксели, клетки тестового окна, пропуск без WGC.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <optional>
#include <thread>

#include "../../src/engine/capture/frame_source.h"
#include "../../src/engine/platform/monitors.h"
#include "../check.h"
#include "test_window.h"

namespace capcheck {

// nullptr — захватывать нечем: тест пропускается.
inline std::shared_ptr<sk::GraphicsDevice> captureDevice() {
    if (!sk::FrameSource::supported()) {
        std::printf("  ПРОПУСК: Windows.Graphics.Capture недоступен\n");
        return nullptr;
    }
    auto device = sk::GraphicsDevice::create();
    if (!device) {
        std::printf("  ПРОПУСК: нет Direct3D 11 (%08X)\n", static_cast<unsigned>(device.error().native));
        return nullptr;
    }
    return device.value();
}

inline bool pixelIs(const sk::Image& image, int x, int y, std::uint32_t rgb, int tolerance = 3) {
    if (x < 0 || y < 0 || x >= image.size.w || y >= image.size.h) return false;
    const std::uint8_t* pixel = image.row(y) + static_cast<std::size_t>(x) * 4;
    const int expected[3] = {static_cast<int>(rgb & 0xFF), static_cast<int>((rgb >> 8) & 0xFF),
                             static_cast<int>((rgb >> 16) & 0xFF)};
    for (int c = 0; c < 3; ++c) {
        if (std::abs(static_cast<int>(pixel[c]) - expected[c]) > tolerance) return false;
    }
    return true;
}

// Число клеток окна, чей центр в картинке другого цвета. origin — угол окна в координатах картинки.
inline int wrongCells(const sk::Image& image, const TestWindow& window, sk::PointI origin = {}, int tolerance = 3) {
    int wrong = 0;
    for (int row = 0; row < TestWindow::kRows; ++row) {
        for (int column = 0; column < TestWindow::kColumns; ++column) {
            const sk::PointI at = window.cellCenter(column, row);
            if (!pixelIs(image, origin.x + at.x, origin.y + at.y, TestWindow::cellColor(column, row), tolerance)) {
                ++wrong;
            }
        }
    }
    return wrong;
}

// Первый кадр может опередить композицию только что показанного окна, поэтому условие ждём.
template <class F>
bool until(F&& condition, std::chrono::milliseconds limit = std::chrono::milliseconds(2500)) {
    const auto deadline = std::chrono::steady_clock::now() + limit;
    while (std::chrono::steady_clock::now() < deadline) {
        if (condition()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    return condition();
}

inline std::optional<sk::MonitorInfo> monitorOf(HWND window) {
    return sk::findMonitor(::MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY));
}

// Угол окна относительно угла монитора.
inline sk::PointI placeOn(const TestWindow& window, const sk::MonitorInfo& monitor) {
    const sk::RectI bounds = window.bounds();
    return {bounds.x - monitor.bounds.x, bounds.y - monitor.bounds.y};
}

}  // namespace capcheck
