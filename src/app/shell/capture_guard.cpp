#include "capture_guard.h"

namespace sk {
namespace {

#ifndef WDA_EXCLUDEFROMCAPTURE
#define WDA_EXCLUDEFROMCAPTURE 0x00000011
#endif

HHOOK g_hook = nullptr;

bool isTopLevel(HWND window) {
    return (GetWindowLongPtrW(window, GWL_STYLE) & WS_CHILD) == 0 && GetAncestor(window, GA_PARENT) == GetDesktopWindow();
}

LRESULT CALLBACK beforeMessage(int code, WPARAM wParam, LPARAM lParam) {
    if (code == HC_ACTION) {
        const auto* m = reinterpret_cast<const CWPSTRUCT*>(lParam);
        const bool showing = (m->message == WM_SHOWWINDOW && m->wParam) ||
                             (m->message == WM_WINDOWPOSCHANGING &&
                              (reinterpret_cast<const WINDOWPOS*>(m->lParam)->flags & SWP_SHOWWINDOW));
        if (showing && isTopLevel(m->hwnd)) CaptureGuard::protect(m->hwnd);
    }
    return CallNextHookEx(g_hook, code, wParam, lParam);
}

}  // namespace

bool CaptureGuard::enabled() {
    static const bool on = [] {
        wchar_t value[4]{};
        return GetEnvironmentVariableW(L"SK_UI_SCREENSHOTS", value, 4) == 0 || value[0] != L'1';
    }();
    return on;
}

void CaptureGuard::install() {
    if (!g_hook) g_hook = SetWindowsHookExW(WH_CALLWNDPROC, beforeMessage, nullptr, GetCurrentThreadId());
}

bool CaptureGuard::protect(HWND window) {
    if (!enabled()) return true;
    DWORD current = 0;
    if (GetWindowDisplayAffinity(window, &current) && current == WDA_EXCLUDEFROMCAPTURE) return true;
    return SetWindowDisplayAffinity(window, WDA_EXCLUDEFROMCAPTURE) != FALSE;
}

bool CaptureGuard::verify() {
    if (!enabled()) return true;
    bool ok = true;
    EnumWindows(
        [](HWND window, LPARAM param) -> BOOL {
            DWORD process = 0;
            GetWindowThreadProcessId(window, &process);
            if (process != GetCurrentProcessId() || !IsWindowVisible(window)) return TRUE;
            RECT r{};
            GetWindowRect(window, &r);
            if (r.right <= r.left || r.bottom <= r.top) return TRUE;
            if (!protect(window)) *reinterpret_cast<bool*>(param) = false;
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&ok));
    return ok;
}

}  // namespace sk
