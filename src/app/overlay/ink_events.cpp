#include "../../engine/platform/win.h"

#include "ink_session.h"

#include <algorithm>
#include <cstdlib>
#include <string_view>

#include "../model/app_controller.h"
#include "ink_focus.h"

namespace sk {
namespace {

bool down(int key) { return ::GetKeyState(key) < 0; }

// Обычное окно программы (настройки, история, справка): при переходе в него рисование заканчивается.
bool ownPlainWindow(HWND window) {
    if (!window || ::GetWindowThreadProcessId(window, nullptr) != ::GetCurrentThreadId()) return false;
    const LONG_PTR style = ::GetWindowLongPtrW(window, GWL_STYLE);
    if ((style & WS_CAPTION) != WS_CAPTION) return false;
    // Панель и палитра помечены как служебные окна: переход к ним рисование не прерывает и без «поверх окон».
    return (::GetWindowLongPtrW(window, GWL_EXSTYLE) & (WS_EX_TOPMOST | WS_EX_TOOLWINDOW)) == 0;
}

std::wstring clipboardText(HWND owner) {
    std::wstring text;
    if (!::OpenClipboard(owner)) return text;
    if (const HANDLE data = ::GetClipboardData(CF_UNICODETEXT)) {
        if (const auto* chars = static_cast<const wchar_t*>(::GlobalLock(data))) {
            const std::size_t limit = ::GlobalSize(data) / sizeof(wchar_t);
            std::size_t length = 0;
            while (length < limit && length < InkTextEdit::kLimit && chars[length]) ++length;
            text.assign(chars, length);
            ::GlobalUnlock(data);
        }
    }
    ::CloseClipboard();
    return text;
}

}  // namespace

std::optional<LRESULT> InkSession::message(UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_SETCURSOR:
        if (!active_ || LOWORD(lParam) != HTCLIENT) return std::nullopt;
        ::SetCursor(cursor());
        return TRUE;
    case WM_KEYDOWN:
        if (active_ && keyDown(wParam)) return 0;
        return std::nullopt;
    case WM_KEYUP:
        if (wParam == VK_SPACE && space_) passthrough(false);
        return std::nullopt;
    case WM_CHAR:
        // Управляющие знаки (Enter, Backspace, Esc, Ctrl+буква) разобраны по WM_KEYDOWN.
        if (edit_ && wParam >= 0x20 && wParam != 0x7F) {
            const wchar_t typed = static_cast<wchar_t>(wParam);
            edit_->insert(std::wstring_view{&typed, 1});
            textChanged();
        }
        return 0;
    case WM_CLOSE:
        requestExit();
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wParam) == WA_INACTIVE && active_ && ownPlainWindow(reinterpret_cast<HWND>(lParam)))
            app().post([this] { requestExit(); });
        return std::nullopt;
    default:
        if (!active_ || !canvas_) return std::nullopt;
        return input_.handle(canvas_->hwnd(), message, wParam, lParam);
    }
}

void InkSession::paint(const OverlayFrame& frame) {
    if (!renderer_ || context_.get() != &frame.context) {
        context_.copy_from(&frame.context);
        renderer_ = std::make_unique<InkRenderer>(context_, frame.device.dwrite);
    }
    InkPicture shown;
    shown.shapes = picture();
    shown.scale = scale();
    if (const InkShape* selected = selection()) shown.selection = shapeBounds(*selected);
    if (edit_) shown.edit = &*edit_;
    if (active_ && hintUntil_ != 0) shown.hint = L"Рисование · Esc для возврата";
    if (canvas_) shown.hintArea = canvas_->visibleArea();
    const AppState& state = app().state();
    shown.colors = overlayColors(state.darkTheme, state.highContrast);
    paintInk(frame, *renderer_, shown);
}

void InkSession::tick() {
    // Отпускание пробела могло уйти программе, в которую щёлкнули.
    if (space_ && (::GetAsyncKeyState(VK_SPACE) & 0x8000) == 0) passthrough(false);
    if (pending_) publish(true);
    if (hintUntil_ != 0 && ::GetTickCount64() >= hintUntil_) {
        hintUntil_ = 0;
        if (canvas_) canvas_->invalidate();
    }
}

void InkSession::passthrough(bool on) {
    if (space_ == on || !canvas_) return;
    space_ = on;
    canvas_->setPassthrough(on);
    if (!on) focusCanvas();
}

void InkSession::focusCanvas() {
    if (!canvas_ || ::GetForegroundWindow() == canvas_->hwnd()) return;
    ::SetForegroundWindow(canvas_->hwnd());
    ::SetFocus(canvas_->hwnd());
}

bool InkSession::drawingWindow(HWND window) const {
    return (canvas_ && window == canvas_->hwnd()) || isOwnWindow(window, kPaletteTitle);
}

// Холст с рисунками остаётся на экране и пропускает мышь, поэтому сам клавиатуру не отдаёт.
void InkSession::returnFocus() {
    if (!drawingWindow(::GetForegroundWindow())) return;
    HWND target = previous_;
    if (!target || !::IsWindowVisible(target) || ::IsIconic(target)) target = target_.window;
    if (target && ::IsWindowVisible(target) && !::IsIconic(target)) ::SetForegroundWindow(target);
}

void InkSession::requestExit() {
    if (exitRequested) exitRequested();
}

bool InkSession::textKey(WPARAM key, bool control) {
    switch (key) {
    case VK_ESCAPE: cancelText(); return true;  // первый Esc отменяет правку, второй выходит из рисования
    case VK_RETURN:
        if (control) {
            finishText();
            return true;
        }
        edit_->insert(L"\n");
        break;
    case VK_BACK: edit_->backspace(); break;
    case VK_DELETE: edit_->erase(); break;
    case VK_LEFT: edit_->left(); break;
    case VK_RIGHT: edit_->right(); break;
    case VK_UP: edit_->line(-1); break;
    case VK_DOWN: edit_->line(1); break;
    case VK_HOME: edit_->home(); break;
    case VK_END: edit_->end(); break;
    case 'V':
        if (!control || !canvas_) return false;
        edit_->insert(clipboardText(canvas_->hwnd()));
        break;
    default: return false;
    }
    textChanged();
    return true;
}

void InkSession::nudge(int dx, int dy) {
    const InkShape* selected = selection();
    if (!selected || !document_.beginTransform(selected->id)) return;
    const int step = down(VK_SHIFT) ? 10 : 1;
    document_.moveBy(static_cast<float>(dx * step), static_cast<float>(dy * step));
    document_.endTransform();
    present();
}

bool InkSession::keyDown(WPARAM key) {
    const bool control = down(VK_CONTROL);
    if (edit_) return textKey(key, control);
    switch (key) {
    case VK_ESCAPE:
        if (gesture_.active()) {
            input_.reset();
            gesture_.cancel();
            present();
        } else {
            requestExit();
        }
        return true;
    case 'Z':
        if (!control) return false;
        if (down(VK_SHIFT)) redo();
        else undo();
        return true;
    case 'Y':
        if (!control) return false;
        redo();
        return true;
    case VK_DELETE:
        if (const InkShape* selected = selection()) {
            input_.reset();
            gesture_.release();
            document_.erase(selected->id);
            gesture_.select(0);
            present();
        }
        return true;
    case VK_LEFT: nudge(-1, 0); return true;
    case VK_RIGHT: nudge(1, 0); return true;
    case VK_UP: nudge(0, -1); return true;
    case VK_DOWN: nudge(0, 1); return true;
    case VK_SPACE:
        if (!gesture_.active()) passthrough(true);
        return true;
    case VK_F6: focusOwnWindow(kPaletteTitle); return true;
    default: return false;
    }
}

HCURSOR InkSession::cursor() {
    RegionHandle handle = RegionHandle::None;
    if (tool_ == InkTool::Select) {
        handle = gesture_.handleAt(hover_, reach());
        if (handle == RegionHandle::None && document_.hitTest(hover_, reach())) handle = RegionHandle::Move;
    }
    const unsigned dpi = canvas_ ? ::GetDpiForWindow(canvas_->hwnd()) : 96u;
    return cursors_.forTool(tool_, handle, dpi);
}

void InkSession::pointerDown(PointF at, bool eraserEnd) {
    focusCanvas();
    hintUntil_ = 0;
    hover_ = at;
    const ULONGLONG now = ::GetTickCount64();
    const bool twice = now - downAt_ <= ::GetDoubleClickTime() &&
                       std::abs(at.x - down_.x) <= static_cast<float>(::GetSystemMetrics(SM_CXDOUBLECLK)) &&
                       std::abs(at.y - down_.y) <= static_cast<float>(::GetSystemMetrics(SM_CYDOUBLECLK));
    downAt_ = twice ? 0 : now;
    down_ = at;

    if (edit_) {
        const SizeI size = measureInkText(edit_->text, edit_->style.fontSize);
        const float pad = reach();
        const float width = std::max(static_cast<float>(size.w), edit_->style.fontSize * 3);
        const float height = std::max(static_cast<float>(size.h), edit_->style.fontSize * 1.33f);
        if (at.x >= edit_->at.x - pad && at.y >= edit_->at.y - pad && at.x <= edit_->at.x + width + pad &&
            at.y <= edit_->at.y + height + pad) {
            edit_->caret = inkCaretAt(*edit_, at);
            textChanged();
            return;
        }
        finishText();
        if (tool_ == InkTool::Text) return;  // щелчок мимо только завершает подпись
    }
    const InkTool used = eraserEnd ? InkTool::Eraser : tool_;
    if (used == InkTool::Text) {
        startText(at);
        return;
    }
    if (used == InkTool::Select && twice) {
        const auto hit = document_.hitTest(at, reach());
        const auto& shapes = document_.shapes();
        const auto found = std::find_if(shapes.begin(), shapes.end(),
                                        [&hit](const InkShape& s) { return hit && s.id == *hit; });
        if (found != shapes.end() && found->tool == InkTool::Text) {
            editShape(*found);
            return;
        }
    }
    const InkShape* before = selection();
    const std::uint32_t previous = before ? before->id : 0;
    gesture_.press(used, toolStyle(used), at, reach());
    present();
    if (gesture_.selected() != previous && changed) changed();  // палитра показывает стиль выделенного
}

void InkSession::pointerMove(const std::vector<PointF>& path, bool shift) {
    if (path.empty()) return;
    hover_ = path.back();
    if (!gesture_.active()) return;
    for (const PointF& p : path) gesture_.move(p, shift);
    present(false);
}

void InkSession::pointerUp(PointF at, bool shift) {
    hover_ = at;
    if (!gesture_.active()) return;
    gesture_.move(at, shift);
    pointerLost();
}

void InkSession::pointerLost() {
    if (!gesture_.active()) return;
    gesture_.release();
    if (const InkShape* selected = selection()) measure(selected->id);
    present();
}

}  // namespace sk
