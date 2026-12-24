// Указатель в ролике того же размера, что на экране. Эталон — кадр Windows, где указатель рисует она сама:
// при увеличенном указателе GetIconInfo отдаёт прежнюю маленькую картинку. Параметры Windows тест не меняет,
// а проверяет те, что стоят сейчас; другие размеры и масштабы на стенде ставит scripts/ci/pointer-size.ps1.
#include "../../src/engine/capture/capture_border.h"
#include "../../src/engine/capture/capture_interop.h"
#include "../../src/engine/capture/gpu_lock.h"
#include "../../src/engine/platform/clock.h"
#include "../../src/engine/render/gpu_surface.h"
#include "../../src/engine/render/pointer_tracker.h"
#include "capture_checks.h"

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.DirectX.h>

using namespace sk;
using namespace capcheck;

namespace {

namespace wgc = winrt::Windows::Graphics::Capture;
using winrt::Windows::Graphics::DirectX::DirectXPixelFormat;

constexpr std::uint32_t kPaper = 0x40A0C0;  // ни чёрный, ни белый, ни их обращение: видны все части указателя
constexpr int kContrast = 90;               // мягкая тень указателя не считается его частью
constexpr int kSide = 700;

struct PointerGuard {
    POINT was{};
    bool known = ::GetCursorPos(&was) != FALSE;
    ~PointerGuard() {
        if (known) ::SetCursorPos(was.x, was.y);
    }
};

// Кадр монитора вместе с указателем. Пусто, если Windows не отдала ни одного.
std::optional<Image> screenWithPointer(const GraphicsDevice& device, const MonitorInfo& monitor) {
    const auto interop = winrt::get_activation_factory<wgc::GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
    wgc::GraphicsCaptureItem item{nullptr};
    const auto iid = winrt::guid_of<wgc::IGraphicsCaptureItem>();
    winrt::check_hresult(
        interop->CreateForMonitor(monitor.handle, reinterpret_cast<const GUID&>(iid), winrt::put_abi(item)));
    const auto pool = wgc::Direct3D11CaptureFramePool::CreateFreeThreaded(
        device.winrtDevice, DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, item.Size());
    const auto session = pool.CreateCaptureSession(item);
    session.IsCursorCaptureEnabled(true);
    hideCaptureBorder(session);
    session.StartCapture();

    Readback readback;
    Image image;
    bool ready = false;
    const Ticks deadline = now() + 2 * kTicksPerSecond;
    // Первый кадр может быть снят до того, как указатель дошёл до нового места: берётся последний за 0,4 с.
    for (Ticks last = deadline; now() < std::min(deadline, last);) {
        const auto frame = pool.TryGetNextFrame();
        if (!frame) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            continue;
        }
        const auto access = frame.Surface().as<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
        winrt::com_ptr<ID3D11Texture2D> texture;
        winrt::check_hresult(access->GetInterface(__uuidof(ID3D11Texture2D), texture.put_void()));
        {
            const GpuLock lock(device);
            readback.copy(device, *texture, monitor.bounds.size());
        }
        ready = !readback.fetch(device, image);
        if (last == deadline) last = now() + 400 * kTicksPerMs;
    }
    session.Close();
    pool.Close();
    if (!ready) return std::nullopt;
    return image;
}

// Рамка точек, отличных от фона, относительно острия указателя.
RectI drawnOnScreen(const Image& screen, const RectI& paper, PointI tip) {
    int left = kSide, top = kSide, right = -kSide, bottom = -kSide;
    for (int y = paper.y; y < paper.bottom(); ++y) {
        for (int x = paper.x; x < paper.right(); ++x) {
            if (pixelIs(screen, x, y, kPaper, kContrast)) continue;
            left = std::min(left, x - tip.x), right = std::max(right, x - tip.x + 1);
            top = std::min(top, y - tip.y), bottom = std::max(bottom, y - tip.y + 1);
        }
    }
    return right <= left ? RectI{} : RectI::fromEdges(left, top, right, bottom);
}

RectI drawnByUs(const CursorImage& cursor) {
    int left = kSide, top = kSide, right = -kSide, bottom = -kSide;
    for (int y = 0; y < cursor.size.h; ++y) {
        for (int x = 0; x < cursor.size.w; ++x) {
            const std::size_t i = static_cast<std::size_t>(y) * static_cast<std::size_t>(cursor.size.w) +
                                  static_cast<std::size_t>(x);
            if (cursor.bgra[i * 4 + 3] < 128 && (cursor.inverted.empty() || cursor.inverted[i] == 0)) continue;
            left = std::min(left, x - cursor.hotspot.x), right = std::max(right, x - cursor.hotspot.x + 1);
            top = std::min(top, y - cursor.hotspot.y), bottom = std::max(bottom, y - cursor.hotspot.y + 1);
        }
    }
    return right <= left ? RectI{} : RectI::fromEdges(left, top, right, bottom);
}

DWORD pointerSetting() {
    DWORD size = 0, bytes = sizeof(size);
    ::RegGetValueW(HKEY_CURRENT_USER, L"Control Panel\\Cursors", L"CursorBaseSize", RRF_RT_REG_DWORD, nullptr, &size,
                   &bytes);
    return size;
}

}  // namespace

TEST(pointer_is_as_large_as_on_the_screen) {
    const auto device = captureDevice();
    if (!device) return;
    TestWindow window(60, 60, kSide, kSide, TestWindow::Surface::Solid, kPaper);
    REQUIRE(window.ready());
    const auto monitor = monitorOf(window.hwnd());
    REQUIRE(monitor.has_value());
    const RectI paper{placeOn(window, *monitor).x, placeOn(window, *monitor).y, kSide, kSide};
    const PointerGuard guard;
    const auto tracker = PointerTracker::create();
    tracker->setTarget(CaptureTarget::ofWindow(window.hwnd()));
    std::printf("      размер указателя в Windows %lu, масштаб экрана %u%%\n", pointerSetting(),
                monitor->dpi * 100 / 96);

    const std::pair<const char*, LPCWSTR> shapes[] = {
        {"стрелка", IDC_ARROW}, {"текст", IDC_IBEAM},        {"рука", IDC_HAND},
        {"крест", IDC_CROSS},   {"край окна", IDC_SIZENWSE},
    };
    for (const auto& [name, id] : shapes) {
        ::SetClassLongPtrW(window.hwnd(), GCLP_HCURSOR, reinterpret_cast<LONG_PTR>(::LoadCursorW(nullptr, id)));
        const PointI tip{paper.x + kSide / 2, paper.y + kSide / 2};
        ::SetCursorPos(monitor->bounds.x + tip.x - 9, monitor->bounds.y + tip.y);
        std::this_thread::sleep_for(std::chrono::milliseconds(60));
        ::SetCursorPos(monitor->bounds.x + tip.x, monitor->bounds.y + tip.y);
        PointerState state;
        if (!until([&] { return state = tracker->sample(window.bounds(), now()), state.image != nullptr; })) {
            std::printf("  ПРОПУСК: Windows не показывает указатель\n");
            return;
        }
        const auto screen = screenWithPointer(*device, *monitor);
        REQUIRE(screen.has_value());
        const RectI real = drawnOnScreen(*screen, paper, tip), ours = drawnByUs(*state.image);
        std::printf("      %s: на экране %dx%d от (%d, %d), у нас %dx%d от (%d, %d), картинка %dx%d\n", name, real.w,
                    real.h, real.x, real.y, ours.w, ours.h, ours.x, ours.y, state.image->size.w, state.image->size.h);
        if (real.w == 0) {
            std::printf("  ПРОПУСК: указателя нет в кадре Windows\n");
            return;
        }
        // Картинку масштабируют разные фильтры, поэтому край может отличаться на точку-две.
        const int slack = 2 + std::max(real.w, real.h) / 16;
        CHECK(std::abs(real.x - ours.x) <= slack);
        CHECK(std::abs(real.y - ours.y) <= slack);
        CHECK(std::abs(real.right() - ours.right()) <= slack);
        CHECK(std::abs(real.bottom() - ours.bottom()) <= slack);
    }
}
