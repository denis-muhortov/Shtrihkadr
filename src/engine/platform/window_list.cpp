#include "window_list.h"

#include <dwmapi.h>

#include <map>

#include "window_names.h"

namespace sk {
namespace {

constexpr const wchar_t* kFrameHost = L"ApplicationFrameWindow";

struct ProcessName {
    std::wstring path;
    std::wstring name;
};
using NameCache = std::map<DWORD, ProcessName>;

std::wstring windowClass(HWND window) {
    wchar_t buffer[256]{};
    const int length = ::GetClassNameW(window, buffer, 256);
    return std::wstring(buffer, length > 0 ? static_cast<std::size_t>(length) : 0);
}

// InternalGetWindowText не шлёт сообщений окну и не зависает на «не отвечающей» программе.
std::wstring windowTitle(HWND window) {
    wchar_t buffer[512]{};
    const int length = ::InternalGetWindowText(window, buffer, 512);
    return std::wstring(buffer, length > 0 ? static_cast<std::size_t>(length) : 0);
}

// Окно UWP принадлежит ApplicationFrameHost, а содержимое — дочернему окну самого приложения.
HWND coreWindow(HWND frame) { return ::FindWindowExW(frame, nullptr, L"Windows.UI.Core.CoreWindow", nullptr); }

bool isShellClass(const std::wstring& name) {
    return name == L"Progman" || name == L"WorkerW" || name == L"Shell_TrayWnd" || name == L"Shell_SecondaryTrayWnd";
}

bool isCandidate(HWND window) {
    if (!::IsWindowVisible(window)) return false;
    DWORD processId = 0;
    ::GetWindowThreadProcessId(window, &processId);
    if (processId == ::GetCurrentProcessId() || window == ::GetShellWindow()) return false;

    const LONG_PTR style = ::GetWindowLongPtrW(window, GWL_EXSTYLE);
    const bool appWindow = (style & WS_EX_APPWINDOW) != 0;
    if ((style & WS_EX_TOOLWINDOW) != 0 && !appWindow) return false;
    if (::GetWindow(window, GW_OWNER) != nullptr && !appWindow) return false;

    DWORD cloaked = 0;
    if (SUCCEEDED(::DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked != 0) {
        return false;
    }
    const std::wstring name = windowClass(window);
    if (isShellClass(name)) return false;
    // У свёрнутого приложения дочернее окно отсоединено, поэтому пустой рамкой считаем только развёрнутую.
    if (name == kFrameHost && !::IsIconic(window) && coreWindow(window) == nullptr) return false;
    return !windowTitle(window).empty();
}

WindowInfo buildInfo(HWND window, NameCache& names) {
    WindowInfo info;
    info.handle = window;
    ::GetWindowThreadProcessId(window, &info.processId);
    info.title = windowTitle(window);
    info.frame = windowFrame(window);
    info.minimized = ::IsIconic(window) != FALSE;

    const bool hosted = windowClass(window) == kFrameHost;
    if (hosted) {
        if (const HWND content = coreWindow(window)) ::GetWindowThreadProcessId(content, &info.processId);
    }
    auto found = names.find(info.processId);
    if (found == names.end()) {
        ProcessName process;
        process.path = processImagePath(info.processId);
        process.name = appDisplayName(process.path);
        found = names.emplace(info.processId, std::move(process)).first;
    }
    info.exePath = found->second.path;
    // Ресурсы версии приложений из пакетов часто пусты или технические: надёжнее заголовок.
    info.app = hosted || found->second.name.empty() ? info.title : found->second.name;
    return info;
}

BOOL CALLBACK collectWindow(HWND window, LPARAM context) {
    try {
        reinterpret_cast<std::vector<HWND>*>(context)->push_back(window);
        return TRUE;
    } catch (...) {
        return FALSE;  // исключение не должно пройти через код Windows
    }
}

}  // namespace

std::vector<WindowInfo> enumerateWindows() {
    std::vector<HWND> handles;  // EnumWindows отдаёт окна верхнего уровня сверху вниз
    ::EnumWindows(collectWindow, reinterpret_cast<LPARAM>(&handles));
    std::vector<WindowInfo> windows;
    NameCache names;
    for (const HWND window : handles) {
        if (!isCandidate(window)) continue;
        WindowInfo info = buildInfo(window, names);
        if (!info.frame.empty()) windows.push_back(std::move(info));
    }
    return windows;
}

std::optional<WindowInfo> describeWindow(HWND window) {
    if (window == nullptr || !::IsWindow(window) || ::GetAncestor(window, GA_ROOT) != window) return std::nullopt;
    NameCache names;
    return buildInfo(window, names);
}

RectI windowFrame(HWND window) {
    RECT rect{};
    if (SUCCEEDED(::DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &rect, sizeof(rect)))) {
        return toRect(rect);
    }
    if (::GetWindowRect(window, &rect)) return toRect(rect);
    return {};
}

unsigned windowDpi(HWND window) {
    const UINT dpi = ::GetDpiForWindow(window);
    return dpi != 0 ? dpi : 96u;
}

bool pointHitsWindow(POINT screen, HWND window) {
    const HWND hit = ::WindowFromPoint(screen);
    return hit != nullptr && window != nullptr && (hit == window || ::GetAncestor(hit, GA_ROOT) == window);
}

}  // namespace sk
