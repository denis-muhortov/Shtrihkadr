#include "pointer_hooks.h"

#include <algorithm>
#include <exception>

#include "../platform/clock.h"
#include "../platform/journal.h"

namespace sk {
namespace {

// Очередь между хуком и циклом того же потока: без выделения памяти и блокировок.
struct HookContext {
    const HookConfig* config = nullptr;
    std::array<HookEvent, 16> events{};
    std::size_t count = 0;

    void push(const HookEvent& event) {
        if (count < events.size()) events[count++] = event;
    }
};

thread_local HookContext* t_context = nullptr;

struct HookTraits {
    using Handle = HHOOK;
    static Handle invalid() { return nullptr; }
    static void close(Handle h) { ::UnhookWindowsHookEx(h); }
};

bool held(int key) { return (::GetAsyncKeyState(key) & 0x8000) != 0; }

LRESULT CALLBACK mouseProc(int code, WPARAM message, LPARAM data) {
    if (code == HC_ACTION && t_context && (message == WM_LBUTTONDOWN || message == WM_RBUTTONDOWN)) {
        const auto& mouse = *reinterpret_cast<const MSLLHOOKSTRUCT*>(data);
        HookEvent event;
        event.point = mouse.pt;
        // Хук видит физические кнопки; кольцо показывает их значение для пользователя.
        event.right = (message == WM_RBUTTONDOWN) != (::GetSystemMetrics(SM_SWAPBUTTON) != 0);
        event.at = now();
        t_context->push(event);
    }
    return ::CallNextHookEx(nullptr, code, message, data);
}

LRESULT CALLBACK keyboardProc(int code, WPARAM message, LPARAM data) {
    if (code == HC_ACTION && t_context && (message == WM_KEYDOWN || message == WM_SYSKEYDOWN)) {
        const DWORD key = reinterpret_cast<const KBDLLHOOKSTRUCT*>(data)->vkCode;
        std::uint32_t modifiers = 0;
        if (held(VK_CONTROL)) modifiers |= Hotkey::kCtrl;
        if (held(VK_MENU)) modifiers |= Hotkey::kAlt;
        if (held(VK_SHIFT)) modifiers |= Hotkey::kShift;
        if (held(VK_LWIN) || held(VK_RWIN)) modifiers |= Hotkey::kWin;
        // AltGr приходит как Ctrl+Alt и набирает обычные символы: такое показывать нельзя.
        const bool altGr = held(VK_RMENU) && (modifiers & Hotkey::kCtrl) != 0;
        if (!altGr && (modifiers & (Hotkey::kCtrl | Hotkey::kAlt)) != 0) {
            for (const ShortcutHint& hint : t_context->config->keys) {
                if (hint.key != key || hint.modifiers != modifiers) continue;
                HookEvent event;
                event.shortcut = &hint.label;
                event.at = now();
                t_context->push(event);
                break;
            }
        }
    }
    return ::CallNextHookEx(nullptr, code, message, data);
}

}  // namespace

bool HookConfig::same(const HookConfig& other) const {
    return mouse == other.mouse &&
           std::equal(keys.begin(), keys.end(), other.keys.begin(), other.keys.end(),
                      [](const ShortcutHint& a, const ShortcutHint& b) { return a.id == b.id; });
}

HookThread::HookThread(HookConfig config, Handler handler)
    : config_(std::move(config)), handler_(std::move(handler)), stop_(makeEvent(true)) {
    if (stop_) thread_ = std::thread([this] { run(); });
    else journalError("pointer.hook", lastError(ErrorCode::CaptureFailed));
}

HookThread::~HookThread() {
    if (!thread_.joinable()) return;
    ::SetEvent(stop_.get());
    thread_.join();
}

void HookThread::run() {
    HookContext context;
    context.config = &config_;
    t_context = &context;

    MSG message{};
    ::PeekMessageW(&message, nullptr, WM_USER, WM_USER, PM_NOREMOVE);  // создать очередь сообщений
    const HINSTANCE module = ::GetModuleHandleW(nullptr);
    Unique<HookTraits> mouse, keyboard;
    if (config_.mouse) {
        mouse.reset(::SetWindowsHookExW(WH_MOUSE_LL, mouseProc, module, 0));
        if (!mouse) journalError("pointer.hook.mouse", lastError(ErrorCode::AccessDenied));
    }
    if (!config_.keys.empty()) {
        keyboard.reset(::SetWindowsHookExW(WH_KEYBOARD_LL, keyboardProc, module, 0));
        if (!keyboard) journalError("pointer.hook.keyboard", lastError(ErrorCode::AccessDenied));
    }

    const HANDLE stop = stop_.get();
    // Хуки вызываются изнутри PeekMessage, поэтому поток ждёт и сообщений, и сигнала остановки.
    while (::MsgWaitForMultipleObjectsEx(1, &stop, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE) == WAIT_OBJECT_0 + 1) {
        while (::PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            ::TranslateMessage(&message);
            ::DispatchMessageW(&message);
        }
        // Обработка может впустить следующий хук, поэтому очередь сначала забирается целиком.
        const auto events = context.events;
        const std::size_t count = std::exchange(context.count, std::size_t{0});
        for (std::size_t i = 0; i < count; ++i) {
            try {
                handler_(events[i]);
            } catch (const std::exception&) {
                journal("pointer.event.dropped");  // пропавшее кольцо не повод ронять процесс
            }
        }
    }
    t_context = nullptr;
}

}  // namespace sk
