#include "system_events.h"

#include <shellapi.h>
#include <windowsx.h>
#include <wtsapi32.h>

#pragma comment(lib, "wtsapi32.lib")

namespace sk {
namespace {

constexpr const wchar_t* kHostClass = L"Shtrihkadr.Host";
constexpr const wchar_t* kRemoteMessage = L"Shtrihkadr.Remote";

}  // namespace

SystemEvents::SystemEvents(Handlers handlers) : handlers_(std::move(handlers)) {
    taskbarCreated_ = RegisterWindowMessageW(L"TaskbarCreated");
    remoteMessage_ = RegisterWindowMessageW(kRemoteMessage);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &SystemEvents::proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kHostClass;
    RegisterClassExW(&wc);
    hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kHostClass, L"Штрихкадр", WS_POPUP, 0, 0, 0, 0,
                            nullptr, nullptr, wc.hInstance, this);
    if (!hwnd_) return;
    // Процесс с повышенными правами не должен терять сообщения обычной оболочки.
    ChangeWindowMessageFilterEx(hwnd_, taskbarCreated_, MSGFLT_ALLOW, nullptr);
    ChangeWindowMessageFilterEx(hwnd_, remoteMessage_, MSGFLT_ALLOW, nullptr);
    WTSRegisterSessionNotification(hwnd_, NOTIFY_FOR_THIS_SESSION);
    power_ = RegisterSuspendResumeNotification(hwnd_, DEVICE_NOTIFY_WINDOW_HANDLE);
}

SystemEvents::~SystemEvents() {
    if (power_) UnregisterSuspendResumeNotification(power_);
    if (hwnd_) {
        WTSUnRegisterSessionNotification(hwnd_);
        SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
        DestroyWindow(hwnd_);
    }
}

LRESULT CALLBACK SystemEvents::proc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
    }
    auto* self = reinterpret_cast<SystemEvents*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, message, wParam, lParam);
    self->hwnd_ = hwnd;
    return self->handle(message, wParam, lParam);
}

LRESULT SystemEvents::handle(UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == taskbarCreated_) {
        handlers_.taskbarCreated();
        return 0;
    }
    if (message == remoteMessage_) {
        handlers_.remote(static_cast<RemoteCommand>(wParam));
        return 0;
    }
    switch (message) {
    case WM_HOTKEY:
        handlers_.hotkey(static_cast<int>(wParam) - 1);
        return 0;
    case kTrayMessage:
        switch (LOWORD(lParam)) {
        case NIN_SELECT:
        case NIN_KEYSELECT:
            handlers_.trayClick();
            break;
        case WM_CONTEXTMENU:
            handlers_.trayMenu(POINT{GET_X_LPARAM(wParam), GET_Y_LPARAM(wParam)});
            break;
        default:
            break;
        }
        return 0;
    case WM_WTSSESSION_CHANGE:
        if (wParam == WTS_SESSION_LOCK || wParam == WTS_CONSOLE_DISCONNECT || wParam == WTS_REMOTE_DISCONNECT)
            handlers_.sessionLocked(true);
        else if (wParam == WTS_SESSION_UNLOCK || wParam == WTS_CONSOLE_CONNECT || wParam == WTS_REMOTE_CONNECT)
            handlers_.sessionLocked(false);
        return 0;
    case WM_POWERBROADCAST:
        if (wParam == PBT_APMSUSPEND) handlers_.suspended(true);
        else if (wParam == PBT_APMRESUMESUSPEND || wParam == PBT_APMRESUMEAUTOMATIC) handlers_.suspended(false);
        return TRUE;
    case WM_DISPLAYCHANGE:
        handlers_.displayChanged();
        return 0;
    case WM_SETTINGCHANGE:
        if (wParam == SPI_SETWORKAREA) handlers_.displayChanged();
        else handlers_.appearanceChanged();
        return 0;
    case WM_SYSCOLORCHANGE:
    case WM_THEMECHANGED:
        handlers_.appearanceChanged();
        return 0;
    case WM_QUERYENDSESSION:
        // Файл записи дописывается сам, а судьбу снимка решает пользователь, даже если идёт запись.
        // При вынужденном завершении не держим.
        if ((lParam & ENDSESSION_CRITICAL) == 0 && handlers_.unsaved()) {
            ShutdownBlockReasonCreate(hwnd_, L"В Штрихкадре есть несохранённые снимки");
            return FALSE;
        }
        if (handlers_.busy()) ShutdownBlockReasonCreate(hwnd_, L"Штрихкадр сохраняет запись");
        return TRUE;
    case WM_ENDSESSION:
        if (wParam) handlers_.endSession();
        ShutdownBlockReasonDestroy(hwnd_);
        return 0;
    default:
        return DefWindowProcW(hwnd_, message, wParam, lParam);
    }
}

SingleInstance::SingleInstance() {
    mutex_ = CreateMutexW(nullptr, FALSE, L"Local\\Shtrihkadr.Instance");
    first_ = mutex_ && GetLastError() != ERROR_ALREADY_EXISTS;
}

SingleInstance::~SingleInstance() {
    if (mutex_) CloseHandle(mutex_);
}

bool SingleInstance::send(RemoteCommand command) {
    // Первая копия могла только что запуститься и ещё не создать окно.
    HWND host = nullptr;
    for (int i = 0; i < 50 && !host; ++i) {
        host = FindWindowW(kHostClass, nullptr);
        if (!host) Sleep(100);
    }
    if (!host) return false;
    DWORD process = 0;
    GetWindowThreadProcessId(host, &process);
    AllowSetForegroundWindow(process);
    return PostMessageW(host, RegisterWindowMessageW(kRemoteMessage), static_cast<WPARAM>(command), 0) != FALSE;
}

void RecordingFlag::set(bool active) {
    if (active && !mutex_) mutex_ = CreateMutexW(nullptr, FALSE, L"Local\\Shtrihkadr.Recording");
    if (!active && mutex_) {
        CloseHandle(mutex_);
        mutex_ = nullptr;
    }
}

}  // namespace sk
