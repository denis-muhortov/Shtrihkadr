// Указатель в ролике того же размера, что на экране. Эталон — кадр Windows, где указатель рисует она сама:
// при увеличенном указателе GetIconInfo отдаёт прежнюю маленькую картинку. Параметры Windows тест не меняет,
// а проверяет те, что стоят сейчас; другие размеры и масштабы на стенде ставит scripts/ci/pointer-size.ps1.
#include "../../src/engine/capture/capture_border.h"
#include "../../src/engine/capture/capture_interop.h"
#include "../../src/engine/capture/gpu_lock.h"
#include "../../src/engine/platform/clock.h"
#include "../../src/engine/render/gpu_surface.h"
#include "../../src/engine/render/cursor_image.h"
#include "../../src/engine/render/pointer_tracker.h"
#include "capture_checks.h"
#include "stand.h"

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

// Указатель программы, а не Windows: чёрный прямоугольник с белой каймой, острие в (side/4, side/4).
HCURSOR ownCursor(int side) {
    std::vector<std::uint32_t> bgra(static_cast<std::size_t>(side) * static_cast<std::size_t>(side));
    for (int y = side / 4; y < side; ++y) {
        for (int x = side / 4; x < side * 3 / 4; ++x) {
            const bool edge = y < side / 4 + 2 || y >= side - 2 || x < side / 4 + 2 || x >= side * 3 / 4 - 2;
            bgra[static_cast<std::size_t>(y * side + x)] = edge ? 0xFFFFFFFF : 0xFF000000;
        }
    }
    const HBITMAP color = ::CreateBitmap(side, side, 1, 32, bgra.data());
    const HBITMAP mask = ::CreateBitmap(side, side, 1, 1, nullptr);
    ICONINFO info{FALSE, static_cast<DWORD>(side / 4), static_cast<DWORD>(side / 4), mask, color};
    const HCURSOR cursor = ::CreateIconIndirect(&info);
    ::DeleteObject(color);
    ::DeleteObject(mask);
    return cursor;
}

// Окно с ровным фоном, над которым указатель сравнивают с кадром Windows.
class PointerScene {
public:
    explicit PointerScene(const MonitorInfo& on)
        : window_(on.bounds.x + 60, on.bounds.y + 60, kSide, kSide, TestWindow::Surface::Solid, kPaper),
          tracker_(PointerTracker::create()) {
        tracker_->setTarget(CaptureTarget::ofWindow(window_.hwnd()));
        monitor_ = monitorOf(window_.hwnd());
        if (!monitor_) return;
        paper_ = {placeOn(window_, *monitor_).x, placeOn(window_, *monitor_).y, kSide, kSide};
        std::printf("      экран %d%s: размер указателя в Windows %lu, масштаб экрана %u%%\n", monitor_->number,
                    monitor_->primary ? ", основной" : "", pointerSetting(), monitor_->dpi * 100 / 96);
    }
    bool ready() const { return window_.ready() && monitor_.has_value(); }

    // false — Windows указателя не показывает, сравнивать не с чем.
    bool compare(const GraphicsDevice& device, const char* name, HCURSOR cursor) {
        ::SetClassLongPtrW(window_.hwnd(), GCLP_HCURSOR, reinterpret_cast<LONG_PTR>(cursor));
        const PointI tip{paper_.x + kSide / 2, paper_.y + kSide / 2};
        ::SetCursorPos(monitor_->bounds.x + tip.x - 9, monitor_->bounds.y + tip.y);
        std::this_thread::sleep_for(std::chrono::milliseconds(60));
        ::SetCursorPos(monitor_->bounds.x + tip.x, monitor_->bounds.y + tip.y);
        std::this_thread::sleep_for(std::chrono::milliseconds(60));
        PointerState state;
        if (!until([&] { return state = tracker_->sample(window_.bounds(), now()), state.image != nullptr; })) {
            std::printf("  ПРОПУСК: Windows не показывает указатель\n");
            return false;
        }
        const auto screen = screenWithPointer(device, *monitor_);
        CHECK(screen.has_value());
        if (!screen) return false;
        const RectI real = drawnOnScreen(*screen, paper_, tip), ours = drawnByUs(*state.image);
        std::printf("      %s: на экране %dx%d от (%d, %d), у нас %dx%d от (%d, %d), картинка %dx%d\n", name, real.w,
                    real.h, real.x, real.y, ours.w, ours.h, ours.x, ours.y, state.image->size.w, state.image->size.h);
        if (real.w == 0) {
            std::printf("  ПРОПУСК: указателя нет в кадре Windows\n");
            return false;
        }
        // Картинку масштабируют разные фильтры, поэтому край может отличаться на точку-две.
        const int slack = 2 + std::max(real.w, real.h) / 16;
        CHECK(std::abs(real.x - ours.x) <= slack);
        CHECK(std::abs(real.y - ours.y) <= slack);
        CHECK(std::abs(real.right() - ours.right()) <= slack);
        CHECK(std::abs(real.bottom() - ours.bottom()) <= slack);
        return true;
    }

private:
    const PointerGuard guard_;
    TestWindow window_;
    std::unique_ptr<PointerTracker> tracker_;
    std::optional<MonitorInfo> monitor_;
    RectI paper_;
};

}  // namespace

TEST(pointer_is_as_large_as_on_the_screen) {
    const auto device = captureDevice();
    if (!device) return;
    const std::pair<const char*, HCURSOR> shapes[] = {
        {"стрелка", ::LoadCursorW(nullptr, IDC_ARROW)},
        {"текст", ::LoadCursorW(nullptr, IDC_IBEAM)},
        {"рука", ::LoadCursorW(nullptr, IDC_HAND)},
        {"крест", ::LoadCursorW(nullptr, IDC_CROSS)},
        {"край окна", ::LoadCursorW(nullptr, IDC_SIZENWSE)},
        // Указатели программ: нарисованный на ходу и взятый из ресурсов (перетаскивание в ole32).
        {"свой 32", ownCursor(32)},
        {"свой 64", ownCursor(64)},
        {"из ресурсов", ::LoadCursorW(::GetModuleHandleW(L"ole32.dll"), MAKEINTRESOURCEW(3))},
    };
    // У каждого экрана свой масштаб, и указатель на них разный.
    for (const MonitorInfo& monitor : enumerateMonitors()) {
        PointerScene scene(monitor);
        REQUIRE(scene.ready());
        for (const auto& [name, cursor] : shapes) {
            if (!cursor) {
                std::printf("      %s: такого указателя в Windows нет\n", name);
                continue;
            }
            if (!scene.compare(*device, name, cursor)) return;
        }
    }
}

TEST(pointer_resized_keeps_tip_and_edges) {
    CursorImage arrow;
    arrow.size = {4, 4};
    arrow.hotspot = {1, 2};
    arrow.bgra.resize(4 * 4 * 4);
    arrow.inverted.resize(4 * 4);
    for (int y = 1; y < 3; ++y) {
        for (int x = 1; x < 3; ++x) {
            for (int c = 0; c < 4; ++c) arrow.bgra[static_cast<std::size_t>((y * 4 + x) * 4 + c)] = 255;
        }
    }
    arrow.inverted[0] = 1;
    const auto large = resizedCursor(arrow, {16, 16});
    REQUIRE(large != nullptr);
    CHECK(large->size == SizeI(16, 16));
    CHECK(large->hotspot == PointI(4, 8));
    CHECK(large->key != 0);
    const auto alpha = [&](int x, int y) { return large->bgra[static_cast<std::size_t>((y * 16 + x) * 4 + 3)]; };
    CHECK_EQ(int{alpha(8, 8)}, 255);
    CHECK_EQ(int{alpha(0, 0)}, 0);
    CHECK_EQ(int{alpha(15, 15)}, 0);
    CHECK(alpha(4, 8) > 100);   // середина кромки осталась на своём месте
    CHECK(alpha(3, 8) < 155);
    CHECK_EQ(int{large->inverted[3 * 16 + 3]}, 1);
    CHECK_EQ(int{large->inverted[4 * 16 + 4]}, 0);
}

// Размер меняют посреди записи: дескриптор стрелки остаётся прежним, а рисунок должен стать новым.
// Меняет параметр Windows, поэтому только на стенде: SK_TEST_POINTER=1 ставит scripts/ci/pointer-size.ps1.
TEST(pointer_follows_new_size) {
    if (!sktest::onStand(L"SK_TEST_POINTER", "размер указателя меняется только на стенде")) return;
    const auto device = captureDevice();
    if (!device) return;
    PointerScene scene(enumerateMonitors().front());
    REQUIRE(scene.ready());
    for (const int size : {32, 96, 48}) {
        ::SystemParametersInfoW(0x2029, 0, reinterpret_cast<void*>(static_cast<INT_PTR>(size)),
                                SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
        std::this_thread::sleep_for(std::chrono::milliseconds(700));
        std::printf("      теперь размер %d\n", size);
        if (!scene.compare(*device, "стрелка", ::LoadCursorW(nullptr, IDC_ARROW))) return;
    }
}
