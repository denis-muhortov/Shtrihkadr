// Жёлтая рамка Windows вокруг источника: при выданном разрешении её нет ни на экране, ни в снимке монитора.
#include "../../src/engine/capture/capture_border.h"
#include "capture_checks.h"

using namespace sk;

namespace {

bool isYellow(COLORREF c) { return c != CLR_INVALID && GetRValue(c) > 180 && GetGValue(c) > 150 && GetBValue(c) < 110; }

// Жёлтые точки настоящего экрана у краёв окна, снаружи и внутри.
int yellowAround(const RectI& r) {
    const HDC screen = ::GetDC(nullptr);
    int count = 0;
    for (int offset = -4; offset <= 4; ++offset) {
        for (int part = 1; part < 10; ++part) {
            const int x = r.x + r.w * part / 10;
            const int y = r.y + r.h * part / 10;
            count += isYellow(::GetPixel(screen, x, r.y + offset));
            count += isYellow(::GetPixel(screen, x, r.bottom() - 1 + offset));
            count += isYellow(::GetPixel(screen, r.x + offset, y));
            count += isYellow(::GetPixel(screen, r.right() - 1 + offset, y));
        }
    }
    ::ReleaseDC(nullptr, screen);
    return count;
}

}  // namespace

TEST(capture_border_is_hidden_when_windows_allows) {
    const auto device = capcheck::captureDevice();
    if (!device) return;
    if (captureBorder() != CaptureBorder::Hidden) {
        std::printf("  ПРОПУСК: Windows не разрешает убирать рамку\n");
        return;
    }
    TestWindow window(200, 200, 480, 360, TestWindow::Surface::Solid, 0x2040A0);
    window.settle();
    REQUIRE(yellowAround(window.bounds()) == 0);
    const auto source = FrameSource::open(device, CaptureTarget::ofWindow(window.hwnd()), nullptr);
    REQUIRE(source.ok());
    REQUIRE(source.value()->waitFresh(0, 2000).ok());
    ::Sleep(700);
    CHECK(yellowAround(window.bounds()) == 0);
}
