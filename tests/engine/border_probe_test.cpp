// Временный зонд: почему жёлтая рамка захвата остаётся вокруг источника. Удаляется вместе с причиной.
#include "../../src/engine/platform/win.h"

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.Security.Authorization.AppCapabilityAccess.h>

#include "../../src/engine/capture/capture_interop.h"
#include "../../src/engine/shot/shot_service.h"
#include "capture_checks.h"
#include "record_harness.h"

using namespace sk;
using namespace rectest;

namespace {

namespace wgc = winrt::Windows::Graphics::Capture;
namespace access = winrt::Windows::Security::Authorization::AppCapabilityAccess;

// Жёлтые точки на настоящем экране: у краёв прямоугольника, снаружи и внутри.
int yellow(RectI r) {
    const HDC screen = ::GetDC(nullptr);
    int count = 0;
    const auto test = [&](int x, int y) {
        const COLORREF c = ::GetPixel(screen, x, y);
        if (c != CLR_INVALID && GetRValue(c) > 180 && GetGValue(c) > 150 && GetBValue(c) < 110) ++count;
    };
    for (int d = -4; d <= 4; ++d) {
        for (int k = 1; k < 10; ++k) {
            test(r.x + r.w * k / 10, r.y + d);
            test(r.x + r.w * k / 10, r.y + r.h - 1 + d);
            test(r.x + d, r.y + r.h * k / 10);
            test(r.x + r.w - 1 + d, r.y + r.h * k / 10);
        }
    }
    ::ReleaseDC(nullptr, screen);
    return count;
}

int request() {
    try {
        return static_cast<int>(
            wgc::GraphicsCaptureAccess::RequestAccessAsync(wgc::GraphicsCaptureAccessKind::Borderless).get());
    } catch (const winrt::hresult_error& error) {
        std::printf("  запрос доступа: %08X\n", static_cast<unsigned>(error.code()));
        return -1;
    }
}

enum class Order { Never, BeforeAccess, AfterAccess, Twice, Toggle, AfterStart };

void variant(const char* name, const GraphicsDevice& device, const TestWindow& window, Order order) {
    wgc::GraphicsCaptureItem item{nullptr};
    const auto interop = winrt::get_activation_factory<wgc::GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
    const auto iid = winrt::guid_of<wgc::IGraphicsCaptureItem>();
    winrt::check_hresult(
        interop->CreateForWindow(window.hwnd(), reinterpret_cast<const GUID&>(iid), winrt::put_abi(item)));
    const auto pool = wgc::Direct3D11CaptureFramePool::CreateFreeThreaded(
        device.winrtDevice, winrt::Windows::Graphics::DirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized, 2,
        item.Size());
    const auto session = pool.CreateCaptureSession(item);
    int status = -9;
    if (order == Order::BeforeAccess || order == Order::Twice) session.IsBorderRequired(false);
    if (order != Order::Never && order != Order::BeforeAccess) status = request();
    if (order == Order::AfterAccess || order == Order::Twice) session.IsBorderRequired(false);
    if (order == Order::Toggle) {
        session.IsBorderRequired(true);
        session.IsBorderRequired(false);
    }
    session.StartCapture();
    if (order == Order::AfterStart) session.IsBorderRequired(false);
    pause(700ms);
    std::printf("  %s: доступ %d, свойство %d, жёлтых точек %d\n", name, status, session.IsBorderRequired() ? 1 : 0,
                yellow(window.bounds()));
    session.Close();
    pool.Close();
    pause(300ms);
}

void consent(HKEY root, const char* name) {
    wchar_t value[64]{};
    DWORD size = sizeof(value);
    const LSTATUS status = ::RegGetValueW(
        root, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\CapabilityAccessManager\\ConsentStore\\graphicsCaptureWithoutBorder",
        L"Value", RRF_RT_REG_SZ, nullptr, value, &size);
    std::printf("  %s: %ld %ls\n", name, static_cast<long>(status), value);
}

}  // namespace

TEST(border_probe) {
    const auto device = capcheck::captureDevice();
    if (!device) return;
    TestWindow window(200, 200, 480, 360, TestWindow::Surface::Solid, 0x2040A0);
    window.settle();
    consent(HKEY_LOCAL_MACHINE, "HKLM");
    consent(HKEY_CURRENT_USER, "HKCU");
    try {
        std::printf("  CheckAccess: %d\n",
                    static_cast<int>(access::AppCapability::Create(L"graphicsCaptureWithoutBorder").CheckAccess()));
    } catch (const winrt::hresult_error& error) {
        std::printf("  CheckAccess: %08X\n", static_cast<unsigned>(error.code()));
    }
    std::printf("  без захвата: жёлтых точек %d\n", yellow(window.bounds()));
    variant("свойство не трогать", *device, window, Order::Never);
    variant("свойство без запроса", *device, window, Order::BeforeAccess);
    variant("запрос, затем свойство", *device, window, Order::AfterAccess);
    variant("свойство, запрос, свойство", *device, window, Order::Twice);
    variant("запрос, вкл, выкл", *device, window, Order::Toggle);
    variant("запрос, старт, свойство", *device, window, Order::AfterStart);
    // Наш путь и то, что при этом видит снимок монитора.
    auto source = FrameSource::open(device, CaptureTarget::ofWindow(window.hwnd()), nullptr);
    REQUIRE(source.ok());
    for (int i = 0; i < 4; ++i) {
        pause(500ms);
        std::printf("  наш источник через %d мс: жёлтых точек %d\n", (i + 1) * 500, yellow(window.bounds()));
    }
    Harness h;
    auto shots = ShotService::create(h.rec.get());
    REQUIRE(shots.ok());
    const auto monitors = enumerateMonitors();
    REQUIRE(!monitors.empty());
    PointerSettings none;
    none.showCursor = false;
    const auto shot = shots.value()->capture(CaptureTarget::monitor(monitors.front().device), none);
    REQUIRE(shot.ok());
    const Image& image = shot.value().image;
    const RectI r = window.bounds();
    int inside = 0;
    for (int d = -4; d <= 4; ++d) {
        const std::uint8_t* p = image.row(r.y + d - monitors.front().bounds.y) +
                                static_cast<std::size_t>(r.x - monitors.front().bounds.x + r.w / 2) * 4;
        std::printf("  снимок монитора, край окна %+d: %02X%02X%02X\n", d, p[2], p[1], p[0]);
        if (p[2] > 180 && p[1] > 150 && p[0] < 110) ++inside;
    }
    std::printf("  рамка попала в снимок монитора: %s\n", inside ? "да" : "нет");
}
