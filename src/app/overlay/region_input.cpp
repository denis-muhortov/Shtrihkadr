// Мышь и клавиатура выделения области. Геометрию рамки считает RegionEditor.
#include "../../engine/platform/win.h"

#include "region_session.h"

#include <windowsx.h>

#include <algorithm>
#include <utility>

namespace sk {
namespace {

constexpr UINT kHintMs = 1600;

HCURSOR cursorFor(RegionHandle handle) {
    LPCWSTR name = IDC_CROSS;
    switch (handle) {
    case RegionHandle::TopLeft:
    case RegionHandle::BottomRight: name = IDC_SIZENWSE; break;
    case RegionHandle::TopRight:
    case RegionHandle::BottomLeft: name = IDC_SIZENESW; break;
    case RegionHandle::Top:
    case RegionHandle::Bottom: name = IDC_SIZENS; break;
    case RegionHandle::Left:
    case RegionHandle::Right: name = IDC_SIZEWE; break;
    case RegionHandle::Move: name = IDC_SIZEALL; break;
    case RegionHandle::None:
    case RegionHandle::New: break;
    }
    return ::LoadCursorW(nullptr, name);
}

}  // namespace

// Координаты рамки — границы пикселей: у последнего пикселя монитора рамка доходит до самого края.
PointI RegionSession::boundary(const RegionScreen& screen, LPARAM lParam) const {
    PointI p{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
    if (p.x >= screen.size().w - 1) p.x = std::max(p.x, screen.size().w);
    if (p.y >= screen.size().h - 1) p.y = std::max(p.y, screen.size().h);
    return p;
}

void RegionSession::showEdgeHint(const RegionScreen& screen) {
    edgeHint_ = true;
    ::SetTimer(screen.window->hwnd(), kRegionHintTimer, kHintMs, nullptr);
}

void RegionSession::activate(int index) {
    if (index == active_) return;
    screens_[static_cast<std::size_t>(active_)].window->invalidate();  // с прежнего экрана уходят рамка и полоса
    active_ = index;
    for (int i = 0; i < static_cast<int>(screens_.size()); ++i)
        if (i != index) screens_[static_cast<std::size_t>(i)].selection.clear();
    entry_.reset();
    hover_.reset();
}

void RegionSession::press(int index, LPARAM lParam) {
    RegionScreen& screen = screens_[static_cast<std::size_t>(index)];
    ::SetCapture(screen.window->hwnd());
    ::SetForegroundWindow(screen.window->hwnd());
    ::SetFocus(screen.window->hwnd());
    const PointF at{static_cast<float>(GET_X_LPARAM(lParam)), static_cast<float>(GET_Y_LPARAM(lParam))};
    if (index == active_) {
        pressed_ = itemAt(screen, at);
        if (pressed_) return;
    }
    activate(index);
    entry_.commit(screen.selection);
    entry_.reset();
    screen.selection.beginDrag(boundary(screen, lParam), toPhysical(10, screen.monitor.dpi));
    refresh();
}

void RegionSession::move(int index, LPARAM lParam) {
    RegionScreen& screen = screens_[static_cast<std::size_t>(index)];
    pointer_ = {static_cast<float>(GET_X_LPARAM(lParam)), static_cast<float>(GET_Y_LPARAM(lParam))};
    if (pointerScreen_ >= 0 && pointerScreen_ != index)
        screens_[static_cast<std::size_t>(pointerScreen_)].window->invalidate();
    pointerScreen_ = index;
    TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, screen.window->hwnd(), 0};
    ::TrackMouseEvent(&track);
    if (screen.selection.dragging()) {
        hover_.reset();
        screen.selection.dragTo(boundary(screen, lParam));
        if (screen.selection.hitEdge()) showEdgeHint(screen);
        refresh();
        return;
    }
    hover_ = index == active_ && !pressed_ ? itemAt(screen, pointer_) : std::nullopt;
    screen.window->invalidate();
}

void RegionSession::release(int index, LPARAM lParam) {
    RegionScreen& screen = screens_[static_cast<std::size_t>(index)];
    const std::optional<RegionItem> pressed = std::exchange(pressed_, std::nullopt);
    if (screen.selection.dragging()) {
        screen.selection.dragTo(boundary(screen, lParam));
        screen.selection.endDrag();
    }
    ::ReleaseCapture();
    const PointF at{static_cast<float>(GET_X_LPARAM(lParam)), static_cast<float>(GET_Y_LPARAM(lParam))};
    if (pressed && itemAt(screen, at) == pressed) run(*pressed);
    else refresh();
}

void RegionSession::run(RegionItem item) {
    if (screens_.empty()) return;
    RegionScreen& screen = screens_[static_cast<std::size_t>(active_)];
    if (item == RegionItem::Width || item == RegionItem::Height) {
        if (entry_.focus != item) entry_.commit(screen.selection);
        entry_.focus = item;
        entry_.typed.clear();
        refresh();
        return;
    }
    entry_.commit(screen.selection);
    switch (item) {
    case RegionItem::Free: screen.selection.setAspect(RegionAspect::Free); break;
    case RegionItem::Wide: screen.selection.setAspect(RegionAspect::Wide16x9); break;
    case RegionItem::Classic: screen.selection.setAspect(RegionAspect::Classic4x3); break;
    case RegionItem::Square: screen.selection.setAspect(RegionAspect::Square); break;
    case RegionItem::Last:
        for (int i = 0; i < static_cast<int>(screens_.size()); ++i) {
            if (!lastFits(screens_[static_cast<std::size_t>(i)])) continue;
            activate(i);
            screens_[static_cast<std::size_t>(i)].selection.apply(last_->region);
            break;
        }
        break;
    case RegionItem::Done: confirm(); return;
    case RegionItem::Cancel: finish(std::nullopt); return;
    case RegionItem::Width:
    case RegionItem::Height: break;
    }
    refresh();
}

void RegionSession::cycle(int step) {
    RegionScreen& screen = screens_[static_cast<std::size_t>(active_)];
    entry_.commit(screen.selection);
    const RegionBarModel now = model(screen);
    int next = entry_.focus ? static_cast<int>(*entry_.focus) : (step > 0 ? -1 : 0);
    for (int i = 0; i < kRegionItems; ++i) {
        next = (next + step + kRegionItems) % kRegionItems;
        if (regionItemEnabled(now, static_cast<RegionItem>(next))) break;
    }
    entry_.typed.clear();
    entry_.focus = static_cast<RegionItem>(next);
    refresh();
}

void RegionSession::key(WPARAM key) {
    RegionScreen& screen = screens_[static_cast<std::size_t>(active_)];
    RegionSelection& selection = screen.selection;
    const int step = ::GetKeyState(VK_SHIFT) < 0 ? 10 : 1;
    const auto nudge = [&](int dx, int dy) {
        entry_.commit(selection);
        selection.nudge(dx * step, dy * step);
        if (selection.hitEdge()) showEdgeHint(screen);
    };
    switch (key) {
    case VK_ESCAPE:
        if (selection.dragging()) {
            selection.cancelDrag();
            ::ReleaseCapture();
        } else if (entry_.focus) {
            entry_.reset();
        } else if (!selection.back()) {
            finish(std::nullopt);
            return;
        }
        break;
    case VK_RETURN:
        if (entry_.field() && !entry_.typed.empty()) {
            entry_.commit(selection);
            entry_.reset();
        } else if (entry_.focus && !entry_.field()) {
            run(*entry_.focus);
            return;
        } else {
            confirm();
            return;
        }
        break;
    case VK_SPACE:
        if (entry_.focus && !entry_.field()) {
            run(*entry_.focus);
            return;
        }
        break;
    case VK_TAB: cycle(::GetKeyState(VK_SHIFT) < 0 ? -1 : 1); return;
    case VK_BACK: {
        const auto& rect = selection.rect();
        entry_.backspace(!rect ? 0 : entry_.focus == RegionItem::Width ? rect->w : rect->h);
        break;
    }
    case VK_NEXT:
    case VK_PRIOR: {
        const int count = static_cast<int>(screens_.size());
        if (count < 2 || selection.dragging()) return;
        activate((active_ + (key == VK_NEXT ? 1 : count - 1)) % count);
        const HWND window = screens_[static_cast<std::size_t>(active_)].window->hwnd();
        ::SetForegroundWindow(window);
        ::SetFocus(window);
        break;
    }
    case VK_LEFT: nudge(-1, 0); break;
    case VK_RIGHT: nudge(1, 0); break;
    case VK_UP: nudge(0, -1); break;
    case VK_DOWN: nudge(0, 1); break;
    default: return;
    }
    refresh();
}

void RegionSession::character(wchar_t c) {
    if (c >= L'0' && c <= L'9') {
        entry_.digit(c);
    } else if ((c == L'x' || c == L'*' || c == L'×' || c == L'х') && entry_.focus == RegionItem::Width) {
        entry_.commit(screens_[static_cast<std::size_t>(active_)].selection);
        entry_.focus = RegionItem::Height;
    } else {
        return;
    }
    refresh();
}

std::optional<LRESULT> RegionSession::message(int index, UINT message, WPARAM wParam, LPARAM lParam) {
    RegionScreen& screen = screens_[static_cast<std::size_t>(index)];
    switch (message) {
    case WM_SETCURSOR: {
        POINT at{};
        ::GetCursorPos(&at);
        ::ScreenToClient(screen.window->hwnd(), &at);
        const PointF p{static_cast<float>(at.x), static_cast<float>(at.y)};
        if (index == active_ && !screen.selection.dragging() && itemAt(screen, p))
            ::SetCursor(::LoadCursorW(nullptr, IDC_HAND));
        else
            ::SetCursor(cursorFor(screen.selection.hitTest({at.x, at.y}, toPhysical(10, screen.monitor.dpi))));
        return TRUE;
    }
    case WM_LBUTTONDOWN: press(index, lParam); return 0;
    case WM_MOUSEMOVE: move(index, lParam); return 0;
    case WM_LBUTTONUP: release(index, lParam); return 0;
    case WM_CAPTURECHANGED:
        if (screen.selection.dragging()) {
            screen.selection.endDrag();
            refresh();
        }
        pressed_.reset();
        return 0;
    case WM_MOUSELEAVE:
        if (pointerScreen_ == index) pointerScreen_ = -1;
        hover_.reset();
        screen.window->invalidate();
        return 0;
    case WM_KEYDOWN: key(wParam); return 0;
    case WM_CHAR: character(static_cast<wchar_t>(wParam)); return 0;
    case WM_TIMER:
        if (wParam != kRegionHintTimer) return std::nullopt;
        ::KillTimer(screen.window->hwnd(), kRegionHintTimer);
        edgeHint_ = false;
        refresh();
        return 0;
    case WM_CLOSE: finish(std::nullopt); return 0;
    default: return std::nullopt;
    }
}

}  // namespace sk
