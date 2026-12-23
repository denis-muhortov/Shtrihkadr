#include "ink_input.h"

#include <windowsx.h>

#include <algorithm>

namespace sk {
namespace {

constexpr UINT32 kHistoryLimit = 64;
constexpr UINT kTabletQuery = 0x02CC;  // WM_TABLET_QUERYSYSTEMGESTURESTATUS
// Без удержания-как-правой-кнопки и смахиваний: иначе штрих пером начинается с задержкой.
constexpr LRESULT kTabletStatus = 0x00000001 | 0x00000008 | 0x00010000;

bool shiftDown() { return ::GetKeyState(VK_SHIFT) < 0; }

PointF toClient(HWND window, POINT screen) {
    ::ScreenToClient(window, &screen);
    return {static_cast<float>(screen.x), static_cast<float>(screen.y)};
}

bool eraserEnd(UINT32 id) {
    POINTER_PEN_INFO pen{};
    if (!::GetPointerPenInfo(id, &pen)) return false;
    return (pen.penFlags & (PEN_FLAG_ERASER | PEN_FLAG_INVERTED)) != 0;
}

}  // namespace

std::vector<PointF> InkInput::history(HWND window, UINT32 id) const {
    POINTER_INFO entries[kHistoryLimit];
    UINT32 count = kHistoryLimit;
    std::vector<PointF> path;
    if (::GetPointerInfoHistory(id, &count, entries)) {
        count = std::min(count, kHistoryLimit);
        path.reserve(count);
        for (UINT32 i = count; i-- > 0;) path.push_back(toClient(window, entries[i].ptPixelLocation));  // новые первыми
    }
    return path;
}

std::optional<LRESULT> InkInput::pointer(HWND window, UINT message, WPARAM wParam) {
    const UINT32 id = GET_POINTERID_WPARAM(wParam);
    if (message == WM_POINTERCAPTURECHANGED) {
        if (id != pointer_) return std::nullopt;
        pointer_ = 0;
        sink_.pointerLost();
        return 0;
    }
    POINTER_INFO info{};
    if (!::GetPointerInfo(id, &info)) return std::nullopt;
    const PointF at = toClient(window, info.ptPixelLocation);
    if (message == WM_POINTERDOWN) {
        // Правая и средняя кнопки мыши не рисуют.
        if (info.pointerType == PT_MOUSE && (info.pointerFlags & POINTER_FLAG_FIRSTBUTTON) == 0) return std::nullopt;
        if (pressed()) return 0;  // второй палец во время штриха
        pointer_ = id;
        last_ = at;
        sink_.pointerDown(at, info.pointerType == PT_PEN && eraserEnd(id));
        return 0;
    }
    if (message == WM_POINTERUPDATE) {
        if (id != pointer_) {
            if (!pressed()) sink_.pointerHover(at);
            return 0;
        }
        std::vector<PointF> path = history(window, id);
        if (path.empty()) path.push_back(at);
        last_ = at;
        sink_.pointerMove(path, shiftDown());
        return 0;
    }
    if (id != pointer_) return 0;
    pointer_ = 0;
    sink_.pointerUp(at, shiftDown());
    return 0;
}

std::optional<LRESULT> InkInput::mouse(HWND window, UINT message, LPARAM lParam) {
    const PointF at{static_cast<float>(GET_X_LPARAM(lParam)), static_cast<float>(GET_Y_LPARAM(lParam))};
    switch (message) {
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        if (pressed()) return 0;
        mouse_ = window;
        last_ = at;
        ::SetCapture(window);
        sink_.pointerDown(at, false);
        return 0;
    case WM_MOUSEMOVE:
        if (mouse_) {
            last_ = at;
            sink_.pointerMove({at}, shiftDown());
        } else if (!pressed()) {
            sink_.pointerHover(at);
        }
        return 0;
    case WM_LBUTTONUP:
        if (!mouse_) return 0;
        mouse_ = nullptr;  // до ReleaseCapture: он сразу присылает WM_CAPTURECHANGED
        ::ReleaseCapture();
        sink_.pointerUp(at, shiftDown());
        return 0;
    case WM_CAPTURECHANGED:
        if (!mouse_) return 0;
        mouse_ = nullptr;
        sink_.pointerLost();
        return 0;
    default:
        return std::nullopt;
    }
}

std::optional<LRESULT> InkInput::handle(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_POINTERDOWN:
    case WM_POINTERUPDATE:
    case WM_POINTERUP:
    case WM_POINTERCAPTURECHANGED:
        return pointer(window, message, wParam);
    case kTabletQuery:
        return kTabletStatus;
    default:
        return mouse(window, message, lParam);
    }
}

void InkInput::reset() {
    pointer_ = 0;
    if (mouse_) {
        mouse_ = nullptr;
        ::ReleaseCapture();
    }
}

}  // namespace sk
