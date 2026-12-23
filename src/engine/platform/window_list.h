#pragma once
#include <optional>
#include <string>
#include <vector>

#include "win.h"

namespace sk {

struct WindowInfo {
    HWND handle = nullptr;
    DWORD processId = 0;
    std::wstring title;       // показывается только в интерфейсе, в журнал не пишется
    std::wstring app;         // понятное имя программы из ресурсов EXE либо имя файла
    std::wstring exePath;     // для значка и группировки
    RectI frame;              // видимые границы (DWMWA_EXTENDED_FRAME_BOUNDS)
    bool minimized = false;
};

// Окна, которые имеет смысл записывать: видимые, верхнего уровня, не cloaked, не служебные,
// с непустыми границами. Окна собственного процесса не включаются. Порядок — как на экране сверху вниз.
std::vector<WindowInfo> enumerateWindows();
std::optional<WindowInfo> describeWindow(HWND window);

RectI windowFrame(HWND window);
unsigned windowDpi(HWND window);

// Точка рабочего стола принадлежит окну (само окно или его потомок сверху).
bool pointHitsWindow(POINT screen, HWND window);

}  // namespace sk
